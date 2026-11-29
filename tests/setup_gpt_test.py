"""Install onto GPT through OVMF, validate both tables and boot without the CD."""
import pathlib
import struct
import subprocess
import tempfile
import sys
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'Setup'))
from test_setup import Guest


def check_header(disk, lba, other, entries_lba):
    disk.seek(lba * 512)
    header = bytearray(disk.read(512))
    assert header[:8] == b'EFI PART'
    assert struct.unpack_from('<I', header, 12)[0] == 92
    assert struct.unpack_from('<QQ', header, 24) == (lba, other)
    assert struct.unpack_from('<QII', header, 72) == (entries_lba, 128, 128)
    crc = struct.unpack_from('<I', header, 16)[0]
    struct.pack_into('<I', header, 16, 0)
    assert zlib.crc32(header[:92]) == crc
    disk.seek(entries_lba * 512)
    entries = disk.read(128 * 128)
    assert zlib.crc32(entries) == struct.unpack_from('<I', header, 88)[0]
    return entries


with tempfile.TemporaryDirectory(prefix='barnix-gpt-') as temporary:
    directory = pathlib.Path(temporary)
    target = directory / 'gpt.img'
    with target.open('wb') as stream:
        stream.truncate(128 * 1024 * 1024)
    guest = Guest(directory, [target], efi=True)
    try:
        guest.expect('Welcome to Barnix Setup', timeout=40)
        guest.key('ret'); guest.expect('Where should Barnix be installed?')
        guest.key('ret'); guest.expect('Partitioning mode')
        for _ in range(3): guest.key('down')
        guest.key('ret'); guest.expect('Choose what to install')
        guest.key('ret'); guest.expect('Network settings')
        guest.key('ret'); guest.expect('Make this system yours')
        guest.key('ret'); guest.accounts(); guest.expect('Review and confirm')
        guest.type('disk1'); guest.key('ret')
        guest.expect('Barnix is installed!', timeout=180)
    finally:
        guest.close()
    sectors = target.stat().st_size // 512
    with target.open('rb') as stream:
        mbr = stream.read(512)
        assert mbr[450] == 0xee and mbr[510:512] == b'\x55\xaa'
        primary = check_header(stream, 1, sectors - 1, 2)
        backup = check_header(stream, sectors - 1, 1, sectors - 33)
        assert primary == backup
        assert struct.unpack_from('<QQ', primary, 32) == (2048, 2048 + 64 * 2048 - 1)
        assert struct.unpack_from('<QQ', primary, 128 + 32) == (65 * 2048, sectors - 34)
    esp = directory / 'esp.img'
    root = directory / 'root.ext2'
    with target.open('rb') as source:
        source.seek(2048 * 512)
        esp.write_bytes(source.read(64 * 1024 * 1024))
        root.write_bytes(source.read((sectors - 34 - 65 * 2048 + 1) * 512))
    subprocess.run(['fsck.fat', '-n', str(esp)], check=True)
    subprocess.run(['e2fsck', '-fn', str(root)], check=True)
    for transport in ('ide', 'nvme', 'virtio', 'sata'):
        guest = Guest(directory, [target], setup=False, efi=True, transport=transport)
        try:
            guest.login_root()
            guest.command('cat /etc/install.cfg', 'PROFILE=minimal')
            guest.command('write /persisted gpt', 'program exited: 0')
            guest.command('cat /persisted', 'gpt')
        finally:
            guest.close()
        print(f'GPT CD-free UEFI boot: {transport} passed', flush=True)
    # Replacing GPT with MBR must remove the old backup table at disk end.
    guest = Guest(directory, [target], efi=True)
    try:
        guest.expect('Welcome to Barnix Setup', timeout=40)
        guest.key('ret'); guest.expect('Where should Barnix be installed?')
        guest.key('ret'); guest.expect('Partitioning mode')
        guest.key('ret'); guest.expect('Choose what to install')
        guest.key('ret'); guest.expect('Network settings')
        guest.key('ret'); guest.expect('Make this system yours')
        guest.key('ret'); guest.accounts(); guest.expect('Review and confirm')
        guest.type('disk1'); guest.key('ret')
        guest.expect('Barnix is installed!', timeout=180)
    finally:
        guest.close()
    with target.open('rb') as stream:
        mbr = stream.read(512)
        assert mbr[450] == 0xef and mbr[466] == 0x83
        stream.seek((sectors - 33) * 512)
        assert stream.read(33 * 512) == bytes(33 * 512)
    guest = Guest(directory, [target], setup=False, efi=True)
    try:
        guest.login_root()
        guest.command('cat /etc/install.cfg', 'PROFILE=minimal')
    finally:
        guest.close()
    print('GPT-to-MBR reinstall clears backup GPT and boots through UEFI', flush=True)
    print('GPT primary/backup CRC, FAT32, ext2 and CD-free UEFI boot passed')
