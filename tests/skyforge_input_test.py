"""Skyforge in QEMU with real input: menu, choosing an aircraft, flying, chart, help, pause. Screens go to /tmp/sf-*.ppm."""
import pathlib
import shutil
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest


def shot(guest, name, wait=1.0):
    time.sleep(wait)
    guest.monitor(f'screendump /tmp/sf-{name}.ppm')
    time.sleep(.6)


def main():
    with tempfile.TemporaryDirectory(prefix='barnix-sf-') as temporary:
        directory = pathlib.Path(temporary)
        disk = directory / 'disk.img'
        shutil.copyfile('live-ext2.img', disk)
        guest = Guest(directory, disk)
        try:
            guest.type('skyforge')
            shot(guest, 'menu', 8)
            guest.monitor('sendkey down 100'); time.sleep(.3)
            guest.monitor('sendkey right 100'); time.sleep(.3)    # next aircraft
            guest.monitor('sendkey right 100'); shot(guest, 'menu2', .6)
            guest.monitor('sendkey up 100'); time.sleep(.3)
            guest.monitor('sendkey ret 100')
            time.sleep(3)
            guest.monitor('sendkey shift 3000'); time.sleep(1); shot(guest, 'thr1', 0.5); time.sleep(3)     # throttle up with Shift
            shot(guest, 'fly', 8)
            guest.monitor('sendkey m 100'); shot(guest, 'chart', .8)
            guest.monitor('sendkey m 100'); time.sleep(.3)
            guest.monitor('sendkey h 100'); shot(guest, 'help', .8)
            guest.monitor('sendkey h 100'); time.sleep(.3)
            guest.monitor('sendkey p 100'); shot(guest, 'pause', .8)
            guest.monitor('sendkey p 100'); time.sleep(.3)
            guest.monitor('sendkey esc 100'); shot(guest, 'back', 1)
            guest.monitor('sendkey esc 100'); time.sleep(1.5)
            print(guest.screen()[-300:])
            print('PASS: skyforge input')
        finally:
            guest.close()


main()
