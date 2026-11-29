"""A bgodot export in QEMU: python3 tests/bgodot_qemu_test.py EXE [args...]
Writes EXE onto a copy of live-ext2.img as /bin/NAME, runs it, takes screenshots (/tmp/bgodot-shotN.ppm).
GUEST_QEMU="-accel kvm -cpu host -smp 4" makes the guest fast."""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest


def main():
    exe = pathlib.Path(sys.argv[1])
    args = ' '.join(sys.argv[2:])
    name = exe.name
    with tempfile.TemporaryDirectory(prefix='barnix-bgd-') as temporary:
        directory = pathlib.Path(temporary)
        disk = directory / 'disk.img'
        shutil.copyfile('live-ext2.img', disk)
        subprocess.run(['debugfs', '-w', '-R', f'write {exe} /usr/bin/{name}', str(disk)], check=True, capture_output=True)
        subprocess.run(['debugfs', '-w', '-R', f'sif /usr/bin/{name} mode 0100755', str(disk)], check=True, capture_output=True)
        guest = Guest(directory, disk)
        try:
            guest.type(f'{name} {args}'.strip())
            for i in range(4):
                time.sleep(20)
                shot = pathlib.Path('/tmp') / f'bgodot-shot{i}.ppm'
                guest.monitor(f'screendump {shot}')
            print(guest.screen()[-600:])
        finally:
            guest.close()


main()
