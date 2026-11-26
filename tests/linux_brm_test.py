"""brm installs Linux programs from Debian packages and they run in Barnix.

A local repository (scripts/debian_packages.py) is served over HTTP to QEMU's
user network; Barnix boots from the ISO with a 512 MiB disk, brm installs
fish and bash with their libraries, and both run from the shell."""
import functools
import http.server
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, str(pathlib.Path('scripts').resolve()))
from debian_packages import build_repository
from qemu_shell import run

APPS = {'fish': ('system', 'Fish'), 'bash': ('system', 'Bash')}

with tempfile.TemporaryDirectory(prefix='barnix-linux-brm-') as temporary:
    directory = pathlib.Path(temporary)
    repository = directory / 'repo'
    commands = {p.name for p in pathlib.Path('apps/bin').iterdir()}
    lines = build_repository(repository, APPS, commands)
    (repository / 'index2').write_text('# Barnix repository v2\n' + '\n'.join(lines) + '\n')
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(repository))
    handler.log_message = lambda *args: None
    server = http.server.ThreadingHTTPServer(('0.0.0.0', 0), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    port = server.server_address[1]
    disk = directory / 'disk.img'
    shutil.copyfile('live-ext2.img', disk)
    subprocess.run(['truncate', '-s', '512M', str(disk)], check=True)
    subprocess.run(['resize2fs', '-f', str(disk)], check=True, capture_output=True)
    subprocess.run(['python3', 'scripts/install_apps.py', str(disk)], check=True)
    try:
        run(disk, directory, [
            (f'brm set-repo http://10.0.2.2:{port}', ''),
            ('brm -Sy', ''),
            ('brm -S --noconfirm fish bash', 'Done.'),
            ('fish -c "echo fish says (math 6 + 7)"', 'fish says 13'),
            ('bash -c "echo bash says $((6*7))"', 'bash says 42'),
            ('brm -Q', 'fish'),
            # Interactive: the console as a Linux terminal (raw keys, redraws).
            ('fish', '@barnix', (), None),
            ('echo interactive (math 2 + 3)', 'interactive 5', (), None),
            ('set -l n 0; for i in 1 2 3; set n (math $n + $i); end; echo sum $n', 'sum 6', (), None),
            ('exit', '', (), 'bssh>'),
            ('bash', 'root@barnix:', (), None),
            ('echo bash $((20+22))', 'bash 42', (), None),
            ('exit', '', (), 'bssh>'),
            # Barnix commands and /proc from fish, as root and as an ordinary user with sudo.
            ('fish', '@barnix', (), None),
            ('string match "Mem*" < /proc/meminfo', 'MemFree:', (), None),
            ('devices | string match "cpu*"', 'cpu: 1 processor', (), None),
            ('string match "Mem*" < /proc/meminfo', 'MemFree:', (), None),
            ('exit', '', (), 'bssh>'),
            ('useradd bob', 'New password:', (), None),
            ('bobpw', 'Repeat password:', (), None),
            ('bobpw', 'User created'),
            ('su bob', ''),   # root needs no password
            ('fish', 'bob@barnix', (), None),
            ('string match "Mem*" < /proc/meminfo', 'MemFree:', (), None),
            ('devices', 'sound:', (), None),
            ('devices | string match "cpu*"', 'cpu: 1 processor', (), None),
            ('set n (devices); test (count $n) -gt 5; and echo devices said $n[-1]', 'devices said sound:', (), None),
            ('ls /proc', 'meminfo', (), None),
            ('string match "MemTotal*" < /proc/meminfo', 'MemTotal:', (), None),
            ('brm -S --noconfirm bc; echo brm status $status', 'brm status 1', (), None),
            ('sudo brm -Q', 'root password:', (), None),
            ('rootpw', 'libc6', (), None),
            ('echo sudo status $status', 'sudo status 0', (), None),
            ('sudo devices', 'root password:', (), None),
            ('wrongpw', 'Authentication failed', (), None),
            ('exit', '', (), 'bssh>'),
        ], command_timeout=600)
    finally:
        server.shutdown()
    subprocess.run(['e2fsck', '-fn', str(disk)], check=True, capture_output=True)
    listing = subprocess.run(['debugfs', '-R', 'stat /lib/ld-linux.so.2', str(disk)], capture_output=True, text=True).stdout
    assert 'Type: symlink' in listing, listing
print('brm installed Debian fish and bash; both ran in Barnix, fish ran Barnix commands and sudo')
