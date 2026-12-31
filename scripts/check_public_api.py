# SPDX-License-Identifier: GPL-3.0-or-later
"""Preflight for the D126 public source overlay, before merging with the SDK.

Run from an unmodified public checkout, or pass a directory or original release
ZIP. --index checks staged Git blobs, including files missing from disk. This
checks one snapshot only, with an optional direct-parent check for a first release.
Use --match-zip with an independently reviewed ZIP for a byte-for-byte comparison.
No private configuration, SDK, external packages or network access is needed.
"""
import argparse
import hashlib
import io
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import zipfile

APP = 'd126-hubLua/application/rt-thread/md345/'
HEADER = APP + 'config/cloudzao_endpoints.h'
RULES = APP + 'config/api_endpoints.h'
ACCOUNT = APP + 'services/account/hub_account.c'
STORE_HEADER = APP + 'services/store/store_service.h'
STORE_FILES = (STORE_HEADER, APP + 'services/store/store_service.c', APP + 'services/store/store.c',
               APP + 'services/store/store_download.c', APP + 'services/store/store_download.h')
CHECKER = 'scripts/check_public_api.py'
WORKFLOW = '.github/workflows/public-api.yml'
LIST = '开源文件清单.txt'
WIRELESS = 'bsp/peripheral/wireless/aic8800/'
FIELDS = """STORE_HOST STORE_PATH STORE_DOWNLOAD STORE_COVER DEVICE_HOST DEVICE_PATH
CONSOLE_HOST CONSOLE_PATH FIRMWARE_HTTP_HOST FIRMWARE_HTTP_PORT FIRMWARE_HTTP_PATH
NTP_NUMERIC NTP_FIRST NTP_SECOND
CONSOLE_ACTIVATE_SUFFIX DEVICE_FULL_QUERY DEVICE_INCREMENTAL_QUERY DEVICE_ACK_SUFFIX""".split()
PREVIEWS = {
    'docs/images/handheld-white.png': 'de675e9f6514a8580792d10d60430f7af24f1940c853f0135528a8bd9b1fda34',
}
ROOT_FILES = {
    'README_zn.md', *PREVIEWS,
    '.gitignore', '.gitattributes', 'LICENSE', 'LICENSES/Apache-2.0.txt',
    'LICENSES/OFL-1.1.txt', 'NOTICE.md', 'README.md', 'wifi.patch',
    '发布固件.py', 'build.cmd', 'build-boot.cmd', APP + '.gitignore',
    CHECKER, WORKFLOW, LIST,
}
MAX_FILE, MAX_TOTAL = 4 << 20, 32 << 20

# Change only after reviewing the corresponding public files or log calls.
STORE_SHA = '433dce4d15eb2b962c3f6ecc970246e89659042ebd0171fc2985a72da100be8a'
LICENSE_SHA = '8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903'
RULES_SHA = '2f75dea4ca92896bccb27911e19fcfc897bc99492f6026430c0eb07065ef8da7'
LIST_SHA = 'eb9645ead7e313e2454f5ff685c5fedfe7b1d770f9c1b814c85eda85d37721d3'
ACCOUNT_SHA = 'b5b1673e7b326c12c00f3d479166e7ac1dcae1c2ec96a29d28c96e6053f5fc8d'
BUILD_SHA = '071d220909d0531edf12c96fb6ee99ca3e0aaa2222371bcbeb049d0dd250f2cc'
CONTROLS = {
    'NOTICE.md': '5b90038a34f6b8566a901fe42d1703a4469eee76523cc8235e22e8248782b290',
    'LICENSES/Apache-2.0.txt': 'c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4',
    'LICENSES/OFL-1.1.txt': '49ce7ff064ec625e189f342f64ea639dfcfdd4ddef33ce1d742c9edd23a06af3',
    WORKFLOW: '19e25b76898c437e1537e70b8be4638d22db3d0b7e1254e147a11317abda3022',
    '.gitignore': 'c7a12906ac67dbb20d98ba95aa9b8a4c57cb4b9af7eeecfd06dab585c1eb06d7',
    APP + '.gitignore': 'bc7eb09000d8d86ec3af6a6cf064940c421304847260ff89ccbe75ccb6cc545f',
    '.gitattributes': '705fd4d6451a31d36b3df7de96f83f30ac976c9b4a6d1e51671d8e2f33e2d0da',
}
LOGO_SHA = 'f0a1a6ccf7d650f619e39c688dcb11ef19e3a1cff8ef6e99f321a597c0f7e775'
LOG_SHA = 'fcbee9bcf2448f8bb3db094af9b0aab039223f16be74bbccfbf56d38bd57bc08'
LINK_SHA = '1e48d20f1de3bdc98d9c88147b2e2392dedad78994d6cad56be863b507739797'


class Rejected(Exception):
    """Messages must never contain data or paths from the inspected tree."""


def require(ok, reason):
    if not ok:
        raise Rejected(reason)


def digest(text):
    return hashlib.sha256(text.encode('utf-8')).hexdigest()


def regular(path):
    info = path.lstat()
    require(not path.is_symlink() and not (getattr(info, 'st_file_attributes', 0)
            & getattr(stat, 'FILE_ATTRIBUTE_REPARSE_POINT', 0x400)), 'Link or reparse point')
    return info


def directory(root):
    def fail(_):
        raise Rejected('Unreadable folder')
    for folder, dirs, files in os.walk(root, onerror=fail):
        folder = Path(folder)
        if folder == root and '.git' in dirs:
            dirs.remove('.git')
        for name in dirs:
            regular(folder / name)
            require(name.casefold() != '.git', 'Nested repository')
        for name in files:
            if folder == root and name == '.git' and (folder / name).is_file():
                continue  # Git worktree pointer, never part of a ZIP or index
            path = folder / name
            info = regular(path)
            require(stat.S_ISREG(info.st_mode) and info.st_size <= MAX_FILE, 'Non-source or large file')
            yield path.relative_to(root).as_posix(), path.read_bytes()


def archive(path):
    require(path.stat().st_size <= MAX_TOTAL, 'Oversized ZIP')
    raw = path.read_bytes()
    require(raw[-22:-18] == b'PK\x05\x06' and raw[-2:] == b'\0\0', 'Unexpected ZIP trailer')
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        offset = 0
        for item in z.infolist():
            require(item.header_offset == offset and not item.extra and not item.comment
                    and item.orig_filename == item.filename and item.flag_bits in (0, 0x800)
                    and stat.S_IFMT(item.external_attr >> 16) in (0, stat.S_IFREG)
                    and item.compress_type == zipfile.ZIP_DEFLATED and item.file_size <= MAX_FILE,
                    'Unexpected ZIP entry or metadata')
            offset += 30 + len(item.filename.encode('utf-8')) + item.compress_size
            yield item.filename, z.read(item)
        require(offset == z.start_dir, 'Unexpected ZIP padding')


def git_snapshot(root, first_release=None):
    def git(*args, data=b''):
        return subprocess.run(['git', '--no-replace-objects', '-C', str(root), *args],
                              input=data, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                              check=True, env=dict(os.environ, GIT_NO_LAZY_FETCH='1',
                                                   GIT_TERMINAL_PROMPT='0')).stdout

    require(git('rev-parse', '--show-prefix').strip() == b'', 'Use the Git root')
    entries = []
    if first_release:
        require(re.fullmatch(r'[a-f0-9]{40}|[a-f0-9]{64}', first_release), 'Expected a full base commit ID')
        # Read the actual commit object. Replacements, grafts and shallow history
        # must not hide an extra parent, or let a different checkout pass.
        head = git('rev-parse', '--verify', 'HEAD^{commit}').strip().decode('ascii')
        headers = git('cat-file', 'commit', head).split(b'\n\n', 1)[0].splitlines()
        parents = [h[7:] for h in headers if h.startswith(b'parent ')]
        require(parents == [first_release.encode()], 'Not a single commit on top of the audited base')
        listing = git('ls-tree', '--full-tree', '-r', '-z', head)
    else:
        listing = git('ls-files', '--stage', '-z')
    for record in listing.split(b'\0'):
        if not record:
            continue
        meta, name = record.split(b'\t', 1)
        if first_release:
            mode, kind, oid = meta.split()
            require(mode == b'100644' and kind == b'blob', 'Unexpected release tree mode')
        else:
            mode, oid, stage = meta.split()
            require(mode in (b'100644', b'100755') and stage == b'0', 'Git link or unresolved conflict')
        entries.append((name.decode('utf-8'), oid))
    request = b''.join(oid + b'\n' for _, oid in entries)
    sizes = git('cat-file', '--batch-check=%(objectsize)', data=request).splitlines()
    require(len(sizes) == len(entries) and sum(map(int, sizes)) <= MAX_TOTAL, 'Invalid index size')
    blobs = io.BytesIO(git('cat-file', '--batch', data=request))
    for name, oid in entries:
        key, kind, size = blobs.readline().split()
        require(key == oid and kind == b'blob' and int(size) <= MAX_FILE, 'Invalid Git object')
        data = blobs.read(int(size))
        require(len(data) == int(size) and blobs.read(1) == b'\n', 'Truncated Git object')
        yield name, data


def snapshot(entries):
    files = {}
    total = 0
    for name, data in entries:
        parts = name.split('/')
        require(name not in files and not set(parts).intersection({'', '.', '..', '.git'})
                and '\\' not in name and ':' not in name and name.isprintable(),
                'Duplicate or unsafe file name')
        total += len(data)
        require(total <= MAX_TOTAL and len(files) < 2000, 'Oversized snapshot')
        require(parts[-1].rstrip(' .').casefold() not in ('cloudzao_local.h', 'store.ini'),
                'Remove local service override')
        files[name] = data
    require(len({p.casefold() for p in files}) == len(files), 'Ambiguous path casing')
    return files


def text(data):
    return data.decode('utf-8').replace('\r\n', '\n')


def store_digest(files):
    # Pin the compiled settings checks and request builders, including relative
    # routes and fragments which do not look like complete service URLs.
    require(all(name in files for name in STORE_FILES), 'Missing store service source')
    return digest('\n'.join(name + '\t' + digest(text(files[name])) for name in sorted(STORE_FILES)))


def template():
    prefix = ('/* SPDX-License-Identifier: GPL-3.0-or-later */\n#pragma once\n\n'
              '#if __has_include("cloudzao_local.h")\n#include "cloudzao_local.h"\n#else\n')
    return prefix + ''.join('#define ' + key + ' ""\n' for key in FIELDS) + '#endif\n'


# The snapshot includes third-party notices, so review complete link inventories
# instead of whitelisting entire domains. Digest matches never print their input.
LOG_CALL = re.compile(
    r'\b(?:rt_kprintf|rt_kputs|printf|printf_r|puts|putchar|fprintf|vprintf|vfprintf|'
    r'printk|perror|rt_hw_console_output|console_write|ulog_output|syslog|'
    r'rt_device_write|rt_console_set_device|rt_hw_serial_putc|rt_hw_uart_putc|'
    r'console_(?:puts?|putc)|fputs|fwrite|fputc|putc|write|v?dprintf|'
    r'ulog_(?:raw|voutput|hexdump)|wpa_hexdump\w*|lua_writestring\w*|'
    r'(?:\w+_)?(?:log|dbg|debug|trace|print|dump)(?:_\w+)?|pr_\w+|wpa_\w*print\w*)'
    r'\s*\((?:"(?:[^"\\]|\\.)*"|[^;"])*;', re.I)
LINK = re.compile(r'(?:https?|wss?)://[a-z0-9\[][^\s"\'<>)]*', re.I)
SERVICE = re.compile(r'#\s*(?:define|undef)\s+(?:' + '|'.join(FIELDS) + r')\b|'
                     r'[-/][DU]\s*(?:' + '|'.join(FIELDS) + r')\b')
SWITCH = re.compile(
    r'(?:#\s*(?:define|undef)\s+|[-/][DU]\s*)'
    r'(?:D126_STORE_RUNTIME|STORE_INI_FILE|D126_ENABLE_(?:STORE|AI|PROFILE|ONLINE_OTA)|'
    r'HAS_(?:STORE|CLOCK|CONSOLE|PROFILE|AI|ONLINE_OTA))\b')
# Block accidental pastes of local service settings, including relative routes.
STORE_SETTING = re.compile(
    r'\b(?:origin[ \t]*=[ \t]*["\x27]?(?:https?:|//)|'
    r'(?:list|cover|download)[ \t]*=[ \t]*["\x27]?/|'
    r'ntp_(?:ip|first|second)[ \t]*=[ \t]*["\x27]?[a-z0-9])', re.I)
SECRET = re.compile(
    r'-----BEGIN [A-Z ]*PRIVATE KEY-----|authorization:\s*(?:bearer|basic)\s+[\w./+=-]+|'
    r'(?:api[_-]?key|(?:access[_-]?)?token|client[_-]?secret|password|passwd|private[_-]?key)'
    r'["\x27]?\s*[:=]\s*(?:"[^"\r\n]+"|\x27[^\x27\r\n]+\x27)|'
    r'\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[\w]{40,}|AKIA[A-Z0-9]{16})\b', re.I)
HOST = re.compile(r'["\x27](?:[a-z0-9_-]+\.)+(?:[a-z]{2,12}|\d{1,3})(?=[:/"\x27])', re.I)
BARE = re.compile(
    r'(?<![\w.-])(?:[a-z0-9_-]+\.)+(?:cn|com|io|net|org|dev|xyz|local|test|invalid|ai|cloud|'
    r'site|app|cc|top|tech|co)(?![\w.-])|(?<![\d.])(?:\d{1,3}\.){3}\d{1,3}(?![\d.])', re.I)
CONFIG = re.compile(
    r'^\s*(?:#\s*(?:define|undef)\s+|\w+\s*=\s*|[-/][DU]\s*)'
    r'[^\n]*(?:_HOST|_DOMAIN|_PATH|_URL|_PORT|_SERVER|API_KEY|_SECRET|_TOKEN|_PASSWORD)\b[^\n]*',
    re.I | re.M)


def inventories(files):
    logs, links = [], []
    for name, data in sorted(files.items()):
        if name.endswith('.png'):
            expected = LOGO_SHA if name == APP + 'tools/cloudzao-logo.png' else PREVIEWS.get(name)
            require(hashlib.sha256(data).hexdigest() == expected, 'Review binary asset and metadata')
            continue
        s = text(data)
        if name != HEADER:
            require(not SERVICE.search(s), 'Service macro override outside the template')
        require(not SECRET.search(s), 'Potential embedded credential')
        c_source = name.endswith(('.c', '.h', '.inc', '.patch'))
        if c_source:
            # Join continued lines, adjacent string literals and escaped bytes.
            s = s.replace('\\\n', '')
            s = re.sub(r'"\s*(?:/\*(?:[^*]|\*(?!/))*\*/\s*)?"', '', s)
            s = re.sub(r'\\x([a-fA-F0-9]{2})', lambda m: chr(int(m[1], 16)), s)
            logs.extend(name + '\t' + m[0] for m in LOG_CALL.finditer(s))
            require(not SECRET.search(s), 'Potential encoded credential')
        if name != RULES:
            require(not SWITCH.search(s), 'Unexpected service switch override')
        require(not STORE_SETTING.search(s), 'Remove embedded store settings')
        for pattern in (LINK, HOST, BARE, CONFIG):
            links.extend(name + '\t' + m[0] for m in pattern.finditer(s))
    return len(logs), digest('\n'.join(logs)), digest('\n'.join(links))


def verify(files):
    require(HEADER in files and text(files[HEADER]) == template(),
            'Invalid service template: exactly 18 empty definitions required')
    require(RULES in files and digest(text(files[RULES])) == RULES_SHA,
            'Review derived API paths and enable conditions')
    require(store_digest(files) == STORE_SHA, 'Review store settings and request builders')
    require(ACCOUNT in files and digest(text(files[ACCOUNT])) == ACCOUNT_SHA,
            'Review account queries and acknowledgement path')
    for name, expected_hash in CONTROLS.items():
        require(name in files and digest(text(files[name])) == expected_hash,
                'Review public workflow, notices and Git controls')
    require('LICENSE' in files and digest(text(files['LICENSE'])) == LICENSE_SHA,
            'Root GPL license missing or changed')
    require(LIST in files and digest(text(files[LIST])) == LIST_SHA, 'Review SDK file list')
    names = text(files[LIST]).splitlines()
    expected = ROOT_FILES | {'d126-hubLua/' + n for n in names if not n.startswith(WIRELESS)}
    require(set(files) == expected, 'Extra or missing files in public overlay')
    build = [n + '\t' + digest(text(files[n])) for n in sorted(files)
             if n != CHECKER and n.endswith(('.bat', '.cmd', '.py', 'SConscript', '.html', '.patch'))]
    require(digest('\n'.join(build)) == BUILD_SHA, 'Review build scripts, provisioning page and Wi-Fi patch')
    count, logs, links = inventories(files)
    require(logs == LOG_SHA, 'Log calls changed: review formats and arguments')
    require(links == LINK_SHA, 'Review changed URLs or host literals')
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', nargs='?', type=Path, default=Path(__file__).resolve().parents[1])
    source = parser.add_mutually_exclusive_group()
    source.add_argument('--index', action='store_true', help='read the Git staging area')
    source.add_argument('--first-release', metavar='BASE_SHA',
                        help='verify HEAD is one commit above the reviewed public base, requires --match-zip')
    parser.add_argument('--match-zip', type=Path, help='require exact contents of an approved source ZIP')
    args = parser.parse_args()
    try:
        root = args.source.absolute()
        regular(root)
        require(args.first_release is None or (args.first_release and args.match_zip),
                'First release needs an audited base and ZIP')
        if args.index or args.first_release:
            entries = git_snapshot(root, args.first_release)
        elif root.is_dir():
            entries = directory(root)
        else:
            entries = archive(root)
        files = snapshot(entries)
        if args.match_zip:
            regular(args.match_zip)
            require(files == snapshot(archive(args.match_zip)), 'Snapshot differs from the approved ZIP')
        count = verify(files)
    except Rejected as error:
        print('FAIL:', error, file=sys.stderr)
        return 1
    except Exception:
        # Exceptions can contain untrusted names, URLs or configuration values.
        print('FAIL: cannot read or validate source snapshot', file=sys.stderr)
        return 1
    if args.first_release:
        print('PASS: one release commit on the specified base, exact ZIP files')
    print(f'PASS: {len(files)} files, {len(FIELDS)} empty settings, {count} log pattern matches unchanged')
    return 0


if __name__ == '__main__':
    sys.exit(main())
