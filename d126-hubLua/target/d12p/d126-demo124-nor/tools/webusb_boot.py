# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the original USB RAM updater and the WebUSB flash SPL from one board configuration."""
from pathlib import Path
import subprocess

BOARD = 'd126-demo124-nor'
PROJECT = f'd12p_{BOARD}_baremetal_bootloader'
CONFIGS = Path('target/configs')
PACK = Path('target/d12p') / BOARD / 'pack'
OPTION = 'CONFIG_AICUPG_WEBUSB'


def build(project, webusb):
    print('Building', project, flush=True)
    subprocess.run('cmd /d /c "call win_cmd.bat --env-only && '
                   f'call scons --apply-def={project}_defconfig && call scons -j 12"',
                   check=True)
    config = Path('.config').read_text(encoding='utf8').splitlines()
    if (f'CONFIG_PRJ_DEFCONFIG_FILENAME="{project}_defconfig"' not in config
            or ('CONFIG_AICUPG_WEBUSB=y' in config) != webusb
            or 'CONFIG_AIC_BOOTLOADER_DUAL_SPL=y' in config):
        raise SystemExit('Unexpected bootloader configuration: ' + project)
    data = (Path('output') / project / 'images/d12p.bin').read_bytes()
    for marker in ('MSFT100'.encode('utf-16le'), b'WINUSB\0\0'):
        if (marker in data) != webusb:
            raise SystemExit('Unexpected USB descriptors: ' + project)
    if b'[hw] boot_console=log' not in data:
        raise SystemExit('Unexpected boot console: ' + project)
    return data


def main():
    flash = CONFIGS / (PROJECT + '_defconfig')
    ram = CONFIGS / (PROJECT + '_ram_defconfig')
    lines = flash.read_text(encoding='utf8').splitlines()
    if lines.count(OPTION + '=y') != 1:
        raise SystemExit('Enable ' + OPTION + ' in ' + flash.name)
    lines[lines.index(OPTION + '=y')] = '# ' + OPTION + ' is not set'
    lines[lines.index(f'CONFIG_PRJ_DEFCONFIG_FILENAME="{flash.name}"')] = (
        f'CONFIG_PRJ_DEFCONFIG_FILENAME="{ram.name}"')

    # The SDK reloads the named defconfig at each SCons invocation. Keep the
    # board file intact and isolate the two object trees even on repeat builds.
    with ram.open('x', encoding='utf8') as out:
        out.write('\n'.join(lines) + '\n')
    try:
        updater = build(PROJECT + '_ram', False)
    finally:
        ram.unlink()
    target = build(PROJECT, True)

    # The SDK copies all full SPLs to the same pack names, and can skip that
    # copy on an incremental build. Select the two explicit outputs instead.
    (PACK / 'bootloader_ram.bin').write_bytes(updater)
    (PACK / 'bootloader.bin').write_bytes(target)
    print(f'Boot images ready: RAM {len(updater)} bytes, flash {len(target)} bytes')


if __name__ == '__main__':
    main()
