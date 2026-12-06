"""ACPI: the `acpi` command lists FACP and DSDT, `poweroff` makes QEMU exit by itself (not a reset),
`reboot` resets the machine (QEMU -no-reboot exits), and the disk is synced before power-off.
64-bit release kernel: BIOS and OVMF, machine pc and q35; 32-bit kernel: BIOS, pc and q35.
usage: acpi_test.py [--quick] [32|64]   (--quick: machine pc only; 32 or 64: one kernel)"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from x86_64_shell_test import Guest


class Machine:
    def __init__(self, directory, bits, firmware, machine, disk=None, no_reboot=True):
        os.environ['QEMU'] = 'qemu-system-x86_64' if bits == 64 else 'qemu-system-i386'
        os.environ['GUEST_QEMU'] = f'-machine {machine}'
        iso = 'barnix64-disk.iso' if bits == 64 and disk else 'barnix64-main.iso' if bits == 64 else 'barnix.iso'
        self.bits = bits
        self.guest = Guest(directory, iso, '1G' if bits == 64 else '256M', firmware, disk, no_reboot)

    def text(self):   # the 64-bit kernel mirrors the console to the debug port (UEFI has no VGA text); 32-bit: VGA
        return self.guest.log() if self.bits == 64 else self.guest.screen()

    def wait(self, marker, seconds=60):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if marker in self.text():
                return self.text()
            time.sleep(.3)
        raise AssertionError(f'no {marker!r}:\n{self.text()}')

    def boot(self):   # to the prompt; a disk install asks to create or enter accounts first
        end = time.monotonic() + 90
        while time.monotonic() < end:
            text = self.text()
            if 'bssh>' in text[max(text.rfind('Welcome, '), 0):] and 'Welcome, ' in text:
                return
            if 'First start' in text and 'Repeat user password' not in text and not getattr(self, 'asked', 0):
                self.asked = 1
                for answer in ('rootpw', 'rootpw', 'tester', 'testerpw', 'testerpw'):
                    time.sleep(2); self.guest.type(answer + '\n')
            elif 'Login:' in text and not getattr(self, 'logged', 0):
                self.logged = 1
                time.sleep(1); self.guest.type('root\n'); time.sleep(1); self.guest.type('rootpw\n')
            time.sleep(.5)
        raise AssertionError('no shell prompt:\n' + self.text())

    def command(self, line):
        self.guest.type(line + '\n')

    def gone(self, seconds=30):   # QEMU exited by itself
        try:
            self.guest.process.wait(timeout=seconds)
        except subprocess.TimeoutExpired:
            raise AssertionError('the machine did not stop:\n' + self.text())

    def close(self):
        self.guest.close()
        try:
            self.guest.process.stdin.close()   # QEMU is gone: no BrokenPipe noise at exit
        except BrokenPipeError:
            pass


def case(bits, firmware, machine, directory):
    name = f'{bits}-bit {firmware} {machine}'
    (directory / 'off').mkdir()
    m = Machine(directory / 'off', bits, firmware, machine, no_reboot=False)   # a reset would restart the guest: only a real power-off ends QEMU
    try:
        m.boot(); m.command('acpi'); text = m.wait('RESET_REG')
        for table in ('FACP', 'DSDT'):
            assert table in text, f'{name}: no {table}:\n{text}'
        assert '_S5_ not found' not in text, text
        m.command('poweroff'); m.gone()
    finally:
        m.close()
    (directory / 'reset').mkdir()
    m = Machine(directory / 'reset', bits, firmware, machine)
    try:
        m.boot(); m.command('reboot'); m.gone()
    finally:
        m.close()
    print(f'{name}: PASS')


def persistence(bits, directory):
    disk = directory / 'disk.img'
    shutil.copyfile('live-ext2.img', disk)
    (directory / 'one').mkdir(); (directory / 'two').mkdir()
    m = Machine(directory / 'one', bits, 'bios', 'pc', disk, no_reboot=False)
    try:
        m.boot(); m.command('write /persist.txt zq7'); time.sleep(2); m.command('poweroff'); m.gone()   # no `sync`: poweroff saves
    finally:
        m.close()
    m = Machine(directory / 'two', bits, 'bios', 'pc', disk)
    try:
        m.boot(); m.command('cat /persist.txt'); m.wait('zq7')
        m.command('poweroff'); m.gone()
    finally:
        m.close()
    print(f'{bits}-bit: a file written before poweroff survives: PASS')


def main():
    quick = '--quick' in sys.argv[1:]
    machines = ('pc',) if quick else ('pc', 'q35')
    sizes = [int(a) for a in sys.argv[1:] if a in ('32', '64')] or [64, 32]
    with tempfile.TemporaryDirectory(prefix='barnix-acpi-') as temporary:
        root = pathlib.Path(temporary)
        n = 0
        for bits, firmwares in ((64, ('bios', 'efi')), (32, ('bios',))):
            if bits not in sizes: continue
            for firmware in firmwares:
                for machine in machines:
                    n += 1; directory = root / str(n); directory.mkdir()
                    case(bits, firmware, machine, directory)
        for bits in sizes:
            n += 1; directory = root / str(n); directory.mkdir()
            persistence(bits, directory)
    print('PASS: acpi')


if __name__ == '__main__':
    main()
