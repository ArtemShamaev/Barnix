"""x86_64: a Barnix program that crashes (division, #GP, stack overflow into the guard page, a fault on an extra
processor core) is stopped with a report and the shell goes on. usage: x86_64_fault_test.py [barnix64-disk.iso]"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
import x86_64_shell_test as t

CASES = (('div', '#DE divide error'), ('gp', '#GP general protection'), ('stack', 'stack overflow (#DF)'),
         ('core', 'extra processor core: #DE divide error'))


def main():
    iso = ROOT / (sys.argv[1] if len(sys.argv) > 1 else 'barnix64-disk.iso')
    os.environ['GUEST_QEMU'] = '-smp 4'
    for firmware in ('bios', 'efi'):
        with tempfile.TemporaryDirectory(prefix='barnix64-fault-') as temporary:
            directory = pathlib.Path(temporary)
            disk = directory / 'disk.img'
            shutil.copyfile(ROOT / 'live-ext2.img', disk)
            for command in ('write tests/fault_probe.elf /usr/bin/fault_probe.elf', 'set_inode_field /usr/bin/fault_probe.elf mode 0100755'):
                subprocess.run(['debugfs', '-w', '-R', command.replace('tests/', str(ROOT / 'tests') + '/'), str(disk)], check=True, capture_output=True)
            guest = t.Guest(directory, iso, '1G', firmware, disk=disk)
            try:
                guest.wait_log('New root password', 90)
                for line in ('rootpw', 'rootpw', 'alice', 'alicepw', 'alicepw'):
                    time.sleep(1.5); guest.type(line + '\n')
                guest.wait_log('Login:', 30)
                time.sleep(1); guest.type('root\n'); time.sleep(1.5); guest.type('rootpw\n')
                guest.wait_log('bssh>', 30)
                for mode, expected in CASES:
                    mark = len(guest.log())
                    guest.type(f'fault_probe.elf {mode}\n')
                    end = time.monotonic() + 40
                    while time.monotonic() < end and 'program exited: 130' not in guest.log()[mark:]:
                        time.sleep(.3)
                    text = guest.log()[mark:]
                    assert 'Program crashed' in text and expected in text and 'program exited: 130' in text, (mode, text)
                    mark = len(guest.log())
                    guest.type('whoami\n')
                    end = time.monotonic() + 10
                    while time.monotonic() < end and 'program exited: 0' not in guest.log()[mark:]:
                        time.sleep(.2)
                    assert 'root' in guest.log()[mark:] and 'program exited: 0' in guest.log()[mark:], guest.log()[mark:]
                    print(f'{firmware} {mode}: stopped, shell alive')
            finally:
                guest.close()
    print('PASS: x86_64 program crashes')


if __name__ == '__main__':
    main()
