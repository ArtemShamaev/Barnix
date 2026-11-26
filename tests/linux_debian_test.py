"""brm installs packages straight from Debian (needs the internet).

Barnix boots from the ISO with a 1 GiB disk; brm downloads Debian's package
list (Packages.xz), resolves htop's and curl's dependencies, unpacks the .deb
files and the programs run; brm -R removes one again."""
import pathlib
import shutil
import subprocess
import tempfile
from qemu_shell import run

with tempfile.TemporaryDirectory(prefix='barnix-debian-') as temporary:
    directory = pathlib.Path(temporary)
    disk = directory / 'disk.img'
    shutil.copyfile('live-ext2.img', disk)
    subprocess.run(['truncate', '-s', '1G', str(disk)], check=True)
    subprocess.run(['resize2fs', '-f', str(disk)], check=True, capture_output=True)
    subprocess.run(['python3', 'scripts/install_apps.py', str(disk)], check=True)
    run(disk, directory, [
        ('brm -Ss debian/htop', 'interactive processes viewer'),
        ('brm -S --noconfirm debian/htop debian/curl', 'Done.'),
        ('htop --version', 'htop 3'),
        ('curl -sS -o /dev/null -w "code %{http_code}" https://example.com/', 'code 200'),
        ('brm -Qs htop', 'htop'),
        ('brm -R --noconfirm htop', ''),
        ('htop --version', 'not found'),
    ], command_timeout=900, memory='1024M', extra_args=['-accel', 'kvm'])
    subprocess.run(['e2fsck', '-fn', str(disk)], check=True, capture_output=True)
print('brm installed Debian htop and curl from Debian, ran them and removed htop')
