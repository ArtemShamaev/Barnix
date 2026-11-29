"""Boots barnix.iso in QEMU, types a command and saves three screenshots: python3 tests/run_in_guest.py COMMAND...
Shots go to /tmp/guest0.ppm, guest1.ppm, guest2.ppm (25 s apart). GUEST_MEMORY=2048M GUEST_QEMU="-accel kvm -cpu host -smp 4"."""
import pathlib
import shutil
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from usb_test import Guest

root = pathlib.Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix='barnix-run-') as t:
    d = pathlib.Path(t)
    disk = d / 'disk.img'
    shutil.copyfile(root / 'live-ext2.img', disk)
    g = Guest(d, disk)
    try:
        g.type(' '.join(sys.argv[1:]))
        for i in range(3):
            time.sleep(25)
            g.monitor(f'screendump /tmp/guest{i}.ppm')
    finally:
        g.close()
