from pathlib import Path
import hashlib, json, re, struct, sys, zlib
base = Path(__file__).resolve().parent
sdk = base / 'd126-hubLua'
src = sdk / 'output/d12p_d126-demo124-nor_rt-thread_md345/images/d12p_d126-demo124-nor_v1.0.0.img'
data = src.read_bytes()
offset, size = struct.unpack_from('<II', data, 332)
if offset != 2048 or size != 8*512:
    raise ValueError("Unexpected image layout")
parts = {}
for i in range(offset, offset+size, 512):
    start, length, crc = struct.unpack_from('<III', data, i+136)
    if start+length > len(data) or zlib.crc32(data[start:start+length]) != crc:
        raise ValueError("Invalid image CRC")
    parts[data[i+8:i+72].split(b'\0')[0]] = data[start:start+length]
font = (sdk/'target/d12p/d126-demo124-nor/pack/game_font.bin').read_bytes()
index = (sdk/'application/rt-thread/md345/ui/game_font.inc').read_text(encoding='ascii')
codes = [int(c) for c in index.split(',') if c.strip()]
if not codes or codes != sorted(set(codes)) or len(font) > 6*1024*1024:
    raise ValueError("Invalid A4 glyph index or partition size")
pos = 0
for points, w, h in ((codes, 18, 20), (codes, 32, 34), (range(32, 127), 20, 34)):
    record = struct.Struct('<I%dx' % (w*h//2))
    end = pos + len(points)*record.size
    if end > len(font) or [cp for cp, in record.iter_unpack(font[pos:end])] != list(points):
        raise ValueError("A4 glyph bank mismatch")
    pos = end
if pos != len(font):
    raise ValueError("Unexpected A4 font size")
if struct.pack('<%dH' % len(codes), *codes) not in parts[b'image.target.os']:
    raise ValueError("OS built with stale glyph index")
if parts[b'image.target.rodata'] != font:
    raise ValueError("Missing or mismatched A4 font resource")
if len(parts[b'image.target.os']) > 4*1024*1024:
    raise ValueError("OS exceeds partition")
header = (sdk/'application/rt-thread/md345/core/hub.h').read_text(encoding='utf8')
match = re.search(r'^#define HUB_VERSION "([0-9]{1,9}(?:\.[0-9]{1,9}){2})"$', header, re.M)
if not match or len(match[1]) >= 16:
    raise ValueError("Expected major.minor.patch fitting the 16-byte OTA version field")
version = match[1]
for marker in (b'D126 LUA '+version.encode()+b']', b'v'+version.encode()+b'\0', b'[hw] fw='+version.encode()+b' up=', b'heap_free=', b'%s.CZL', b'POST /wifi', b'/sdcard/Games', b'/data/d126.wlan', b'HD350128: first frame ready', b'HD350128: auto BL PD17 XPWM4', b'HD350128C30-H-V1', (sdk/'application/rt-thread/md345/services/network/upload.html').read_bytes()):
    if marker not in data:
        raise ValueError("Unexpected firmware")
if b'POST /upload' in data or b'Use Games folder' in data:
    raise ValueError("Legacy game upload endpoint present")
if b'[test] ' in data or b'lcdtest 20mA' in data or b'test complete, BL OFF' in data:
    raise ValueError("Diagnostic firmware")
if b'SEGA MEGA DRIVE' in data or b'gwenesis' in data:
    raise ValueError("MD runtime still present")
os_image = parts[b'image.target.os']
spl = parts[b'image.target.spl']
board = sdk/'target/d12p/d126-demo124-nor'
sys.path.insert(0, str(board/'tools'))
from webusb_check import validate_boot
validate_boot(parts, board/'pack')
if b'[hw] boot_console=log' not in spl or b'[hw] console=log' not in os_image:
    raise ValueError("Rebuild bootloader and application with interactive consoles disabled")
if b'A/B update failed, using previous system %s.' not in spl:
    raise ValueError("Stale bootloader, run build-boot.cmd before build.cmd")
if (b'Start-up from %s' not in spl or b'4m(os),6m(rodata),4m(os_r),512k(data)' not in spl
        or b'ota.cpio' not in os_image or parts[b'image.target.env'] != parts[b'image.target.env_r']):
    raise ValueError("Missing A/B support")
config = (sdk/'application/rt-thread/md345/config/hub_product.h').read_text(encoding='utf8')
def setting(name):
    return re.search(r'^#define '+name+r' "([^"]+)"$', config, re.M)[1].encode('ascii')

tag = setting('HUB_BOARD') + setting('HUB_OTA_TAG')
if len(tag) >= 24 or tag not in os_image:
    raise ValueError("Wrong OTA board or release channel")
tag = tag.ljust(24, b'\0')

def entry(name, payload):
    name = name.encode('ascii') + b'\0'
    fields = (1, 0o100644, 0, 0, 1, 0, len(payload), 0, 0, 0, 0, len(name), 0)
    record = b'070701' + b''.join(b'%08x' % n for n in fields) + name
    return record + bytes(-len(record) % 4) + payload + bytes(-len(payload) % 4)

app = sdk/'application/rt-thread/md345'
sys.path.insert(0, str(app/'tools'))
from build_id import source_digest, check_build, metadata
digest = source_digest(base)
check_build(os_image, digest)
endpoints = app/'config/cloudzao_local.h'
if not endpoints.is_file():
    endpoints = app/'config/cloudzao_endpoints.h'
values = dict(re.findall(rb'^#define (\w+) "([^"]*)"', endpoints.read_bytes(), re.M))
if len(values) != 18 or b' cloud=%d' not in os_image:
    raise ValueError("Missing service configuration or stale OS")
if not any(values.values()) and b'network sync not configured' not in os_image:
    raise ValueError("Rebuild the OS with the empty service settings")
release = base/'build'/('v'+version)
out = release/'烧录固件Lua'
ota = release/'SD升级'
header = tag + struct.pack('<16sII32s', version.encode(), len(os_image),
                           len(font), hashlib.sha256(font).digest())
manifest = header + hashlib.sha256(header + os_image).digest()
package = entry('manifest', manifest) + entry('d12p_os.itb', os_image) + entry('TRAILER!!!', b'')

def save(path, payload):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(payload)
    if path.read_bytes() != payload:
        raise IOError("Copy mismatch")
    (path.parent/'SHA256.txt').write_text(hashlib.sha256(payload).hexdigest()+'  '+path.name+'\n')
    print(path,len(payload))

save(out/f'D126_HD350128_Lua_v{version}.img',data)
save(ota/'ota.cpio',package)
info = metadata(digest,version,data,package)
(release/'build.json').write_text(json.dumps(info,indent=2)+'\n',encoding='utf8')
