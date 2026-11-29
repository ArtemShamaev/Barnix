"""BS: Cities in QEMU: a demo city runs, the game quits.
GUEST_QEMU="-accel kvm -cpu host -smp 4" python3 tests/spacegun_test.py   (a faster guest)"""
import pathlib
import shutil
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest


def main():
    frames = sys.argv[1] if len(sys.argv) > 1 else '400'
    with tempfile.TemporaryDirectory(prefix='barnix-bl-') as temporary:
        directory = pathlib.Path(temporary)
        disk = directory / 'disk.img'
        shutil.copyfile('live-ext2.img', disk)
        guest = Guest(directory, disk)
        try:
            guest.type(f'spacegun auto1 frames={frames}')
            time.sleep(25)
            for i in range(3):
                shot = pathlib.Path('/tmp') / f'spacegun-shot{i}.ppm'
                guest.monitor(f'screendump {shot}')
                time.sleep(12)
            deadline = time.monotonic() + 240
            while time.monotonic() < deadline:
                text = guest.screen()
                if 'program exited' in text:
                    break
                time.sleep(.3)
            else:
                raise AssertionError('spacegun did not exit:\n' + text)
            print([line for line in text.splitlines() if 'program exited' in line][0])
            print('PASS: spacegun auto')
        finally:
            guest.close()


main()
