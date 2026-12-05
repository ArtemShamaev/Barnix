#!/usr/bin/env python3
"""Build one installation LiveCD for Legacy BIOS and x64 UEFI (no loop devices)."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# BARNIX_KERNELS=64: the 64-bit kernels (make setup64); inside the images they keep the names kernel.elf and kernel-efi.elf
KERNELS64 = os.environ.get('BARNIX_KERNELS') == '64'
SETUP_KERNEL_FILES = ('kernel64.elf', 'kernel64-efi.elf') if KERNELS64 else ('kernel.elf', 'kernel-efi.elf')
ROOT_KERNEL_FILES = ('kernel64-main.elf', 'kernel64-main-efi.elf') if KERNELS64 else ('kernel.elf', 'kernel-efi.elf')
IMAGE_KERNEL_NAMES = ('kernel.elf', 'kernel-efi.elf')
SETUP = ROOT / 'Setup'
BUILD = SETUP / 'build'
PARTITION_LBA = 2048
FS_SECTORS = 12288  # 6 MiB template (both kernels); must match ROOT_SECTORS in wizard.c and ext2_import.inc
IMAGE_SIZE = (PARTITION_LBA + FS_SECTORS) * 512
sys.path.insert(0, str(ROOT / 'scripts'))
from install_apps import install
from install_nova import install as install_nova
from install_firmware import install as install_firmware
from add_elf import complete_apps


def run(*args):
    subprocess.run([str(x) for x in args], check=True)


def debug(image, command):
    result = subprocess.run(['debugfs', '-w', '-R', command, str(image)],
                            check=True, capture_output=True, text=True)
    if any(message in result.stderr for message in ('File not found', 'Could not allocate', 'No space')):
        raise RuntimeError(result.stderr)
    return result.stdout


def boot_prefix(directory):
    config = directory / 'early.cfg'
    config.write_text('set timeout=0\n')
    cores = []
    for slot in range(4):
        core_path = directory / f'core{slot}.img'
        run('grub-mkimage', '-O', 'i386-pc', '-o', core_path,
            '-p', f'(,msdos{slot + 1})/boot/grub', '-c', config,
            'biosdisk', 'part_msdos', 'ext2', 'multiboot', 'probe', 'normal', 'test')
        core = bytearray(core_path.read_bytes())
        sectors = (len(core) + 511) // 512
        if len(core) < 512 or sectors >= 511:
            raise ValueError('GRUB core does not fit its embedding slot')
        struct.pack_into('<QHH', core, 500, 2 + slot * 512, sectors - 1, 0x820)
        core[488:500] = bytes(12)
        cores.append(core)
    boot = bytearray(Path('/usr/lib/grub/i386-pc/boot.img').read_bytes())
    if len(boot) != 512 or boot[510:] != b'\x55\xaa':
        raise ValueError('Unsupported GRUB boot.img')
    struct.pack_into('<Q', boot, 0x5c, 1)
    boot[0x64] = 0xff  # Use the BIOS-provided drive, not a hardcoded hd0.
    boot[446:510] = bytes(64)
    struct.pack_into('<B3sB3sII', boot, 446, 0x80, b'\xfe\xff\xff', 0x83,
                     b'\xfe\xff\xff', PARTITION_LBA, FS_SECTORS)
    prefix = bytearray(PARTITION_LBA * 512)
    prefix[:512] = boot
    for slot, core in enumerate(cores):
        start = (1 + slot * 512) * 512
        prefix[start:start + len(core)] = core
    return prefix


def efi_partition(directory, scheme):
    """FAT32 ESP with the standard removable-media fallback boot path."""
    if scheme not in ('msdos', 'gpt'):
        raise ValueError(scheme)
    config = directory / f'efi-{scheme}-early.cfg'
    # GRUB 2.12 (Ubuntu 24.04) leaves $cmdpath empty when the firmware's boot device does not match a disk
    # it knows; then find the root filesystem by its grub.cfg instead.
    config.write_text('if [ -n "$cmdpath" ]; then\n'
                      "  regexp --set=1:bootdisk '^\\(([^,]+),' \"$cmdpath\"\n"
                      f'  set root=($bootdisk,{scheme}2)\n'
                      'else\n'
                      '  search --no-floppy --file --set=root /boot/grub/grub.cfg\n'
                      'fi\n'
                      'set prefix=($root)/boot/grub\n'
                      'configfile $prefix/grub.cfg\n')
    executable = directory / f'BOOTX64-{scheme}.EFI'
    run('grub-mkimage', '-O', 'x86_64-efi', '--compression=none', '-o', executable,
        '-p', '/EFI/BOOT', '-c', config, 'part_msdos', 'part_gpt', 'fat', 'ext2',
        'normal', 'configfile', 'regexp', 'search', 'search_fs_file', 'multiboot', 'probe', 'test', 'efi_gop',
        'video', 'video_bochs', 'video_cirrus', 'echo', 'reboot')
    if (scheme + '2').encode() not in executable.read_bytes():
        raise ValueError('EFI image must expose the partition slot')
    if scheme == 'msdos':
        shutil.copyfile(executable, BUILD / 'BOOTX64.EFI')
    image = directory / f'esp-{scheme}.img'
    with image.open('wb') as stream:
        stream.truncate(64 * 1024 * 1024)
    run('mkfs.fat', '-F', '32', '-h', '2048', '-n', 'BARNIX_EFI', image)
    run('mmd', '-i', image, '::/EFI', '::/EFI/BOOT')
    run('mcopy', '-i', image, executable, '::/EFI/BOOT/BOOTX64.EFI')
    run('fsck.fat', '-n', image)
    # Free clusters need not be copied. Keep the BPB, both FATs, directory and
    # every allocated file byte, including zero padding inside this prefix.
    data = image.read_bytes()
    reserved = struct.unpack_from('<H', data, 14)[0]
    fat_sectors = struct.unpack_from('<I', data, 36)[0]
    data_sector = reserved + data[16] * fat_sectors
    last_cluster = max(i for i in range(2, fat_sectors * 128)
                       if struct.unpack_from('<I', data, reserved * 512 + i * 4)[0] & 0x0fffffff)
    end = (data_sector + (last_cluster - 1) * data[13]) * 512
    if end > len(data):
        raise ValueError('Invalid FAT32 allocation map')
    (BUILD / ('efi-esp-gpt.bin' if scheme == 'gpt' else 'efi-esp.bin')).write_bytes(data[:end])


def main():
    BUILD.mkdir(exist_ok=True)
    manifest = json.loads((SETUP / 'profiles.json').read_text())
    profiles = manifest['profiles']
    if len(profiles) != 3:
        raise ValueError('The wizard currently requires three profiles')
    import re
    selected = {}
    for profile in profiles:
        if not re.fullmatch('[a-z][a-z0-9_-]{0,22}', profile['id']):
            raise ValueError('Invalid profile id')
        inherited = selected[profile['extends']][:] if 'extends' in profile else []
        for name in profile.get('commands', []):
            if not re.fullmatch('[a-z][a-z0-9_-]{0,22}', name):
                raise ValueError('Invalid command name')
            inherited.append(ROOT / 'apps/bin' / name)
        for name in profile.get('examples', []):
            if not re.fullmatch('[a-z][a-z0-9_.-]{0,22}', name):
                raise ValueError('Invalid example name')
            inherited.append(ROOT / 'apps' / name)
        if profile['id'] == 'complete':
            inherited.extend(complete_apps(ROOT))
        selected[profile['id']] = list(dict.fromkeys(inherited))
    with tempfile.TemporaryDirectory(prefix='images-', dir=BUILD) as temporary:
        temp = Path(temporary)
        prefix = boot_prefix(temp)
        efi_partition(temp, 'msdos')
        efi_partition(temp, 'gpt')
        for profile in profiles[:1]:
            fs = temp / (profile['id'] + '.ext2')
            with fs.open('wb') as stream:
                stream.truncate(FS_SECTORS * 512)
            run('mke2fs', '-q', '-t', 'ext2', '-F', '-b', '1024', '-I', '128',
                '-N', '256', '-O', 'none,filetype', fs)
            install(fs, selected[profile['id']], packs=False)  # the 6 MiB template has no room for game asset packs
            install_nova(fs, ROOT / 'tools/nova/build/examples')
            install_firmware(fs, only=('rtw8821c_fw.bin',))
            debug(fs, 'mkdir /boot')
            debug(fs, 'mkdir /boot/grub')
            # BIOS GRUB (MBR) and UEFI GRUB (ESP) both read this file.
            grub_config = temp / 'grub.cfg'
            grub_config.write_text('set timeout=0\nset default=0\n'

                                   'if [ "$grub_platform" = "efi" ]; then\n'
                                   '  insmod efi_gop\n  set gfxpayload=800x600x32,auto\n'
                                   '  set barnix_kernel=/boot/kernel-efi.elf\n'
                                   'else\n  set barnix_kernel=/boot/kernel.elf\nfi\n'
                                   'menuentry "Barnix" {\n'
                                   '  probe --set=boot_uuid --fs-uuid ($root)\n'
                                   '  multiboot ($root)$barnix_kernel root_uuid=$boot_uuid\n'
                                   '  boot\n}\n'
                                   '# brm keeps the kernel it replaced: then GRUB waits two seconds (Esc shows the menu)\n'
                                   'if [ "$grub_platform" = "efi" ]; then set old_kernel=/boot/kernel-efi.old.elf\n'
                                   'else set old_kernel=/boot/kernel.old.elf; fi\n'
                                   'if [ -f ($root)$old_kernel ]; then\n'
                                   'set timeout_style=hidden\nset timeout=2\n'
                                   'menuentry "Barnix (previous kernel)" {\n'
                                   '  probe --set=boot_uuid --fs-uuid ($root)\n'
                                   '  multiboot ($root)$old_kernel root_uuid=$boot_uuid\n'
                                   '  boot\n}\nfi\n')
            debug(fs, f'write "{grub_config}" /boot/grub/grub.cfg')
            for source, kernel in zip(ROOT_KERNEL_FILES, IMAGE_KERNEL_NAMES):
                debug(fs, f'write "{ROOT / source}" /boot/{kernel}')
            for name, content in [('hostname', 'barnix\n'), ('install.cfg',
                                  'PROFILE=' + profile['id'] + '\n')]:
                source = temp / name
                source.write_text(content)
                debug(fs, f'write "{source}" /etc/{name}')
            run('e2fsck', '-fn', fs)
            image = temp / (profile['id'] + '.img')
            image.write_bytes(prefix + fs.read_bytes())
            image.replace(BUILD / image.name)
        staging = temp / 'iso'
        write_iso(staging, profiles, [], 'Barnix Setup')
        print('Built', 'barnix64-setup.iso' if KERNELS64 else 'barnix-setup.iso')
    # The separate Legacy and UEFI installers of earlier builds.
    for name in ('barnix-legacy-setup.iso', 'barnix-efi-setup.iso', 'Setup/barnix-setup.iso'):
        (ROOT / name).unlink(missing_ok=True)


def write_iso(staging, profiles, extra, title, live=ROOT / 'live-ext2.img', name='barnix64-setup.iso' if KERNELS64 else 'barnix-setup.iso'):
    """One LiveCD for both firmwares: GRUB picks the installer kernel by platform."""
    boot = staging / 'boot'
    (boot / 'grub').mkdir(parents=True)
    for source, kernel in zip(SETUP_KERNEL_FILES, IMAGE_KERNEL_NAMES):
        shutil.copyfile(SETUP / source, boot / kernel)
    shutil.copyfile(live, boot / 'live-ext2.img')
    for profile in profiles[:1]:
        source = BUILD / (profile['id'] + '.img')
        if not source.is_file():
            raise FileNotFoundError(f'{source}: run make setup-build first')
        shutil.copyfile(source, boot / (profile['id'] + '.img'))
    shutil.copyfile(BUILD / 'packages/sha256sums', boot / 'packages.sha256')
    shutil.copyfile(BUILD / 'efi-esp.bin', boot / 'efi-esp.bin')
    shutil.copyfile(BUILD / 'efi-esp-gpt.bin', boot / 'efi-esp-gpt.bin')
    modules = ('    module /boot/minimal.img minimal\n    module /boot/packages.sha256 checksums\n'
               '    module /boot/efi-esp.bin esp\n    module /boot/efi-esp-gpt.bin esp-gpt\n')
    for path, module in extra:
        shutil.copyfile(path, boot / path.name)
        modules += f'    module /boot/{path.name} {module}\n'
    (boot / 'grub/grub.cfg').write_text(
        'set timeout=1\nset default=0\n'
        'if [ "$grub_platform" = "efi" ]; then\n'
        '    insmod efi_gop\n    set gfxpayload=800x600x32,auto\n'
        '    set setup_kernel=/boot/kernel-efi.elf\n'
        'else\n    set setup_kernel=/boot/kernel.elf\nfi\n'
        f'menuentry "{title}" {{\n'
        '    multiboot $setup_kernel live\n'
        '    module /boot/live-ext2.img\n' + modules + '    boot\n}\n')
    output = BUILD / name
    # No -d: grub-mkrescue adds every installed platform (i386-pc and x86_64-efi).
    run('grub-mkrescue', '-o', output, staging)
    output.replace(ROOT / name)


def header():
    BUILD.mkdir(exist_ok=True)
    data = json.loads((SETUP / 'profiles.json').read_text())
    if len(data['profiles']) != 3:
        raise ValueError('The wizard currently requires three profiles')
    lines = ['/* Generated from Setup/profiles.json. */',
             '#define SETUP_DISTRIBUTION ' + json.dumps(data['distribution']),
             'static const char *profile_ids[] = {' + ','.join(json.dumps(p['id']) for p in data['profiles']) + '};',
             'static const char *profile_titles[] = {' + ','.join(json.dumps(p['title']) for p in data['profiles']) + '};',
             '__attribute__((unused)) static const char *profile_descriptions[] = {' + ','.join(json.dumps(p['description']) for p in data['profiles']) + '};']
    (BUILD / 'profiles.h').write_text('\n'.join(lines) + '\n')


def gcc_iso():
    """Wrap the existing installer profiles with the GCC-enabled Live filesystem."""
    profiles = json.loads((SETUP / 'profiles.json').read_text())['profiles']
    live = ROOT / 'live-ext2-gcc.img'
    if not live.is_file():
        raise FileNotFoundError(live)
    with tempfile.TemporaryDirectory(prefix='gcc-iso-', dir=BUILD) as temporary:
        # No GCC in barnix-setup.iso: 200 MiB took minutes to load from USB 2.0
        # sticks. This one carries it for offline installs.
        write_iso(Path(temporary) / 'iso', profiles, [(BUILD / 'packages/gcc.bpk', 'gcc')],
                  'Barnix Setup + GCC', live=live, name='barnix-setup-gcc.iso')
    for name in ('barnix-legacy-setup-gcc.iso', 'barnix-efi-setup-gcc.iso'):
        (ROOT / name).unlink(missing_ok=True)
    print('Built barnix-setup-gcc.iso')

if __name__ == '__main__':
    if sys.argv[1:] == ['--header']:
        header()
    elif sys.argv[1:] == ['--gcc-iso']:
        gcc_iso()
    else:
        main()
