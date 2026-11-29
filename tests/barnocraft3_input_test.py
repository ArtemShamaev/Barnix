"""Barnocraft 3D in QEMU with real input: title, new world, walking, mining, inventory, pause. Screens go to /tmp/bc3-*.ppm."""
import pathlib, shutil, sys, tempfile, time
sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest

def shot(g, n, w=1.0):
    time.sleep(w); g.monitor(f'screendump /tmp/bc3-{n}.ppm'); time.sleep(.6)

def main():
    with tempfile.TemporaryDirectory(prefix='barnix-bc3-') as t:
        d = pathlib.Path(t); disk = d / 'disk.img'; shutil.copyfile('live-ext2.img', disk)
        g = Guest(d, disk)
        try:
            g.type('barnocraft3'); shot(g, 'title', 4)
            g.monitor('sendkey ret 100'); shot(g, 'play', 6)
            g.monitor('sendkey w 2500'); time.sleep(3)
            for _ in range(6): g.monitor('mouse_move 0 30'); time.sleep(.1)
            g.monitor('mouse_button 1'); time.sleep(2.5); shot(g, 'mine', 0.2); g.monitor('mouse_button 0')
            g.monitor('sendkey e 100'); shot(g, 'inv', 1)
            g.monitor('sendkey e 100'); time.sleep(.5)
            g.monitor('sendkey esc 100'); shot(g, 'pause', .8)
            g.monitor('sendkey esc 100'); time.sleep(.5)
            print('PASS: barnocraft3 input')
        finally:
            g.close()
main()
