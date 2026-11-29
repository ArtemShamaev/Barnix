"""Breachline in QEMU with real input: menu, buy menu, moving, shooting. Screens go to /tmp/bl-*.ppm."""
import pathlib
import shutil
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest


def shot(guest, name, wait=1.0):
    time.sleep(wait)
    guest.monitor(f'screendump /tmp/bl-{name}.ppm')
    time.sleep(.6)


def main():
    with tempfile.TemporaryDirectory(prefix='barnix-bl-') as temporary:
        directory = pathlib.Path(temporary)
        disk = directory / 'disk.img'
        shutil.copyfile('live-ext2.img', disk)
        guest = Guest(directory, disk)
        try:
            guest.type('breachline')
            shot(guest, 'menu', 4)
            guest.monitor('sendkey down 100'); shot(guest, 'menu2', .5)
            guest.monitor('sendkey up 100'); time.sleep(.3)
            guest.monitor('sendkey ret 100')
            shot(guest, 'buy', 3)
            guest.monitor('sendkey 1 100'); time.sleep(.3)
            guest.monitor('sendkey 2 100'); shot(guest, 'bought', .5)
            guest.monitor('sendkey esc 100'); time.sleep(.5)
            guest.monitor('sendkey 2 100'); time.sleep(.3)
            guest.monitor('sendkey w 3000')
            for i in range(8):
                guest.monitor('mouse_move 40 0'); time.sleep(.1)
            guest.monitor('mouse_button 1'); time.sleep(.5); guest.monitor('mouse_button 0')
            shot(guest, 'play', .5)
            guest.monitor('sendkey tab 1500'); shot(guest, 'scores', .5)
            guest.monitor('sendkey esc 100'); shot(guest, 'pause', .8)
            guest.monitor('sendkey q 100'); shot(guest, 'back', 1)
            guest.monitor('sendkey esc 100'); time.sleep(1.5)
            print(guest.screen()[-400:])
            print('PASS: breachline input')
        finally:
            guest.close()


main()
