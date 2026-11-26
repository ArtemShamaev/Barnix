"""Ctrl+Alt+Backspace stops a stuck program: a native one that computes
forever, polls the keys or sleeps in a loop, Happy Gouse itself (back to
text mode), and a Linux one; the shell goes on."""
import pathlib
import shutil
import subprocess
import tempfile

from qemu_shell import run

ROOT = pathlib.Path(__file__).resolve().parents[1]
STOP = ['ctrl-alt-backspace']
with tempfile.TemporaryDirectory(prefix='barnix-stop-') as temporary:
    directory = pathlib.Path(temporary)
    disk = directory / 'disk.img'
    shutil.copyfile(ROOT / 'live-ext2.img', disk)
    subprocess.run(['debugfs', '-w', '-R', f'write {ROOT / "tests/fault_probe.elf"} /faultprobe', str(disk)],
                   check=True, capture_output=True)
    subprocess.run(['debugfs', '-w', '-R', 'set_inode_field /faultprobe mode 0100755', str(disk)],
                   check=True, capture_output=True)
    subprocess.run(['python3', 'scripts/install_apps.py', str(disk), str(ROOT / 'userland/signal-probe.elf')], check=True)
    run(disk, directory, [
        ('/faultprobe hang', 'Program stopped', STOP),
        ('/faultprobe hangkeys', 'Program stopped', STOP),
        ('/faultprobe hangsleep', 'Program stopped', STOP),
        ('gouse', 'Program stopped', STOP),
        ('./signal-probe.elf spin', 'program exited: 130', STOP),
        ('echo after', 'after'),
    ], extra_args=['-smp', '4', '-m', '1G'], command_timeout=90)
print('Ctrl+Alt+Backspace stopped native programs, Happy Gouse and a Linux program; the shell went on')
