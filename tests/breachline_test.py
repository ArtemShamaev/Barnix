"""Breachline in QEMU: the bots play a match, the game quits and reports its frame rate.
GUEST_QEMU="-accel kvm -cpu host -smp 4" python3 tests/breachline_test.py   (a faster guest)"""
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
            guest.type(f'breachline auto sim=4 map=12 frames={frames}')
            time.sleep(8)
            for i in range(3):
                shot = pathlib.Path('/tmp') / f'breachline-shot{i}.ppm'
                guest.monitor(f'screendump {shot}')
                time.sleep(6)
            deadline = time.monotonic() + 240
            while time.monotonic() < deadline:
                text = guest.screen()
                if 'fps at' in text:
                    break
                time.sleep(.3)
            else:
                raise AssertionError('no frame rate report:\n' + text)
            print([line for line in text.splitlines() if 'fps at' in line][0])
            print('PASS: breachline auto')
        finally:
            guest.close()


main()
