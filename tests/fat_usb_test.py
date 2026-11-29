"""A FAT32 USB flash drive in a real Barnix guest: mount, read, write, unmount, then check on the host."""
import pathlib
import struct
import subprocess
import tempfile

import usb_test


def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, text=True, **kw)


def make_fat(path, size_mib):
    with open(path, 'wb') as f:
        f.truncate(size_mib << 20)
    run('mkfs.fat', '-F', '32', '-s', '1', str(path))
    work = path.parent / 'seed'
    work.mkdir(exist_ok=True)
    (work / 'hello.txt').write_text('hi from linux\n')
    (work / 'Long File Name.txt').write_text('long name works\n')
    run('mcopy', '-i', str(path), str(work / 'hello.txt'), str(work / 'Long File Name.txt'), '::/')
    run('mmd', '-i', str(path), '::/sub')


def check(path, offset=0):
    fat = path.with_suffix('.fat')
    data = path.read_bytes()
    fat.write_bytes(data[offset:])
    if subprocess.run(['fsck.fat', '-n', str(fat)], capture_output=True).returncode:
        raise AssertionError(subprocess.run(['fsck.fat', '-n', str(fat)], capture_output=True, text=True).stdout)
    assert run('mtype', '-i', str(fat), '::/note').stdout == 'usbdata'
    assert run('mtype', '-i', str(fat), '::/sub/inner.txt').stdout == 'inside'


def session(directory, disk):
    guest = usb_test.Guest(directory, disk)
    try:
        guest.attach()
        guest.command('mkdir flash', 'bssh>')
        guest.command('mount usb0 /flash', 'mounted usb0 on /flash')
        guest.command('devices lsblk', 'fat32')
        guest.command('cat /flash/hello.txt', 'hi from linux')
        guest.command('cd /flash', 'bssh>')
        guest.command('ls', 'Long File Name.txt')
        guest.command('write note usbdata', 'bssh>')
        guest.command('cat note', 'usbdata')
        guest.command('write sub/inner.txt inside', 'bssh>')
        guest.command('cd /', 'bssh>')
        guest.command('unmount /flash', 'filesystem unmounted; device may be removed')
        guest.command('mount', 'mounted ram0 on / (ext2)')
    finally:
        guest.close()


def main():
    with tempfile.TemporaryDirectory(prefix='barnix-fat-') as temporary:
        directory = pathlib.Path(temporary)
        disk = directory / 'flash.img'
        make_fat(disk, 64)
        session(directory, disk)
        check(disk)
        print('FAT32 flash drive without a partition table passed')
        raw = directory / 'inner.img'
        make_fat(raw, 32)
        image = bytearray(34 << 20)
        image[510:512] = b'\x55\xaa'
        image[446 + 4] = 0x0C
        struct.pack_into('<II', image, 446 + 8, 2048, (32 << 20) // 512)
        image[1 << 20:(1 << 20) + (32 << 20)] = raw.read_bytes()
        disk.write_bytes(image)
        session(directory, disk)
        check(disk, 1 << 20)
        print('FAT32 flash drive in an MBR partition (type 0x0C) passed')


if __name__ == '__main__':
    main()
