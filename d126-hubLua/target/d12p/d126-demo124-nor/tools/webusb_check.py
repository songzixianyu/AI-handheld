# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate the two complete D126 SPL images, including the packaged USB descriptors."""
import struct


def require(ok, message):
    if not ok:
        raise ValueError(message)


def validate_boot(parts, pack):
    ram, flash = (parts['image.{}.spl'.format(slot).encode()] for slot in ('updater', 'target'))
    # One vendor interface, high-speed bulk IN 1 and OUT 2. The same hardware
    # ID is used in both stages. Only the flash loader advertises WinUSB.
    usb = bytes.fromhex('1201000200000040c3337766')
    bulk = bytes.fromhex('01020001 09022000010100807d 0904000002ffffff00 07058102000200 07050202000200')
    ms = bytes([18, 3]) + 'MSFT100'.encode('utf-16le') + bytes([0x17, 0])
    compat = struct.pack('<IHHB7xBB8s14x', 40, 0x100, 4, 1, 0, 1, b'WINUSB')
    guid = '{94D571C7-2871-4E50-8D77-4087929B391F}\0'.encode('utf-16le')
    prop = (struct.pack('<IHHHIIH', 142, 0x100, 5, 1, 132, 1, 40)
            + 'DeviceInterfaceGUID\0'.encode('utf-16le') + struct.pack('<I', len(guid)) + guid)
    resources = []
    for blob, is_flash, name in ((ram, False, 'bootloader_ram.bin'), (flash, True, 'bootloader.bin')):
        require(256 < len(blob) <= 512 * 1024 and blob[:4] == b'AIC ', 'Invalid AIC SPL')
        version, size, flags, length, load, entry = struct.unpack_from('<6I', blob, 8)
        require((version, size, flags, load, entry) == (0x10001, len(blob), 0, 0x406c0000, 0x406c0100),
                'Unexpected SPL header or execution addresses')
        raw = blob[256:256 + length]
        require(raw and raw == (pack / name).read_bytes(), 'Stale SPL input: ' + name)
        pbp, plen, private, n = struct.unpack_from('<4I', blob, 64)
        require(256 + length <= private and n and private + n <= pbp and plen and pbp + plen <= len(blob),
                'Invalid SPL resource bounds')
        resources.append((blob[private:private + n], blob[pbp:pbp + plen]))
        require(b'[hw] boot_console=log' in raw and b'console=interactive' not in raw, 'Invalid SPL console')
        require(usb + (b'\x10\x02' if is_flash else b'\x01\x01') + bulk in raw, 'Wrong AICUPG USB interface')
        for marker in (ms, compat, prop, b'[WebUSB] External RESET', b'[WebUSB] USB configured', b'extreset'):
            require((marker in raw) == is_flash, 'WebUSB boot stage mismatch')
    require(resources[0] == resources[1], 'SPL board parameters differ')
    require(all(tag not in flash for tag in (b'name:      %s', b'attr:      %s', b'media_type:%s',
                                             b'part table:%s', b'Partition: %s programming done.')),
            'WebUSB console must not echo host metadata')
