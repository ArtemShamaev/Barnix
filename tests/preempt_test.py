"""Timer preemption of Linux processes: a computing child does not hold the
CPU; kill, ignored signals, real nanosleep, and Ctrl+C for a program that
computes forever or waits for a line."""
import pathlib
import shutil
import subprocess
import tempfile
from qemu_shell import run

probe = pathlib.Path('userland/preempt-probe.elf').resolve()
signals = pathlib.Path('userland/signal-probe.elf').resolve()
result = subprocess.run([str(probe)], capture_output=True, timeout=60)
assert result.returncode == 44 and result.stdout == b'preemption passed\n', (result.returncode, result.stdout, result.stderr)
result = subprocess.run([str(signals)], capture_output=True, timeout=60)
assert result.returncode == 45 and result.stdout == b'signals passed\n', (result.returncode, result.stdout, result.stderr)
with tempfile.TemporaryDirectory(prefix='barnix-preempt-') as temporary:
    directory = pathlib.Path(temporary)
    disk = directory / 'preempt.img'
    shutil.copyfile('live-ext2.img', disk)
    subprocess.run(['python3', 'scripts/install_apps.py', str(disk), str(probe), str(signals)], check=True)
    run(disk, directory, [
        ('./preempt-probe.elf', 'program exited: 44'),
        ('./signal-probe.elf', 'program exited: 45'),
        ('./signal-probe.elf spin', 'program exited: 130', ['ctrl-c']),
        ('./signal-probe.elf read', 'program exited: 130', ['ctrl-c']),
        ('echo after', 'after'),
    ], command_timeout=120)
print('Preemption and signals passed on Linux and Barnix: kill, SIG_IGN, nanosleep, Ctrl+C')
