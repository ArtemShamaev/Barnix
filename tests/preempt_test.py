"""Timer preemption of Linux processes: a computing child does not hold the
CPU; kill, ignored signals, real nanosleep, and Ctrl+C for a program that
computes forever or waits for a line."""
import pathlib
import os
import shutil
import subprocess
import tempfile
from qemu_shell import run

release64 = os.environ.get('BARNIX_TEST_64') == '1'

probe = pathlib.Path('userland/preempt-probe.elf').resolve()
signals = pathlib.Path('userland/signal-probe.elf').resolve()
if not release64:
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
    ], command_timeout=120, memory='1G' if release64 else '256M',
        iso='barnix64-disk.iso' if release64 else 'barnix.iso',
        qemu='qemu-system-x86_64' if release64 else 'qemu-system-i386')
print(('64-bit Barnix' if release64 else 'Linux and Barnix') +
      ': preemption and signals passed: kill, SIG_IGN, nanosleep, Ctrl+C')
