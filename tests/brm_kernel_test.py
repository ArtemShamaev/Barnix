"""brm installs the kernel package inside the 64-bit guest: the new kernels land in /boot and the ones they replace
stay as kernel.old.elf / kernel-efi.old.elf. A local repository on 127.0.0.1 (the guest reaches it as 10.0.2.2).
usage: brm_kernel_test.py [barnix64-disk.iso]"""
import functools
import hashlib
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
sys.path.insert(0, str(ROOT / 'tests'))
import system_packages as sp
import x86_64_shell_test as t

PORT = 8091
t.KEYS.update({c.upper(): f'shift-{c}' for c in 'abcdefghijklmnopqrstuvwxyz'})   # brm -S


class Quiet(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def debugfs(image, command, write=False):
    return subprocess.run(['debugfs', *(['-w'] if write else []), '-R', command, str(image)], check=True,
                          capture_output=True, text=True).stdout


def dump(image, path, out):
    out.unlink(missing_ok=True)
    debugfs(image, f'dump {path} {out}')
    return out.read_bytes()


def build_repo(repo):
    names = ('kernel64-main.elf', 'kernel64-main-efi.elf')
    files = {'/boot/kernel.elf': (ROOT / names[0], False), '/boot/kernel-efi.elf': (ROOT / names[1], False)}
    package = sp.Package('barnix-kernel', sp.KERNEL, files, flags='')
    target = repo / 'packages/system'
    target.mkdir(parents=True)
    path = target / 'barnix-kernel.bpz'
    sp.write_bpz(path, package.files)
    line = '|'.join([package.name, package.version, f'packages/system/{path.name}', str(path.stat().st_size), sp.sha256(path),
                     package.description, package.description_ru, package.category, package.flags,
                     str(package.installed_kib()), str(len(package.files))])
    (repo / 'index2').write_text('# Barnix repository v2: name|version|file|size|sha256|description|description.ru|category|flags|installed KiB|files\n'
                                 + line + '\n', encoding='utf-8')
    return names


def main():
    iso = sys.argv[1] if len(sys.argv) > 1 else 'barnix64-disk.iso'
    with tempfile.TemporaryDirectory(prefix='barnix-brm-kernel-') as temporary:
        directory = pathlib.Path(temporary)
        repo = directory / 'repo'
        names = build_repo(repo)
        handler = functools.partial(Quiet, directory=str(repo))
        server = ThreadingHTTPServer(('127.0.0.1', PORT), handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        disk = directory / 'disk.img'
        shutil.copyfile(ROOT / 'live-ext2.img', disk)
        old = {'/boot/kernel.elf': b'OLD BIOS KERNEL\n' * 5000, '/boot/kernel-efi.elf': b'OLD EFI KERNEL\n' * 7000}
        debugfs(disk, 'mkdir /boot', write=True)
        for destination, data in old.items():
            source = directory / destination.split('/')[-1]
            source.write_bytes(data)
            debugfs(disk, f'write {source} {destination}', write=True)
        guest = t.Guest(directory, ROOT / iso, '1G', 'bios', disk=disk)
        try:
            guest.wait_log('New root password', 90)
            for line in ('rootpw', 'rootpw', 'alice', 'alicepw', 'alicepw'):
                time.sleep(1.5); guest.type(line + '\n')
            guest.wait_log('Login:', 30)
            time.sleep(1); guest.type('root\n'); time.sleep(1.5); guest.type('rootpw\n')
            guest.wait_log('bssh>', 30)
            guest.type(f'brm set-repo http://10.0.2.2:{PORT}\n')
            guest.wait_log('Synchronizing', 60); time.sleep(8)
            guest.type('brm --noconfirm -S barnix-kernel\n')
            guest.wait_log('Done.', 180)
            guest.type('sync\n'); time.sleep(2)
        finally:
            guest.close()
            server.shutdown()
        for destination, name in (('/boot/kernel.elf', names[0]), ('/boot/kernel-efi.elf', names[1])):
            installed = dump(disk, destination, directory / 'got')
            assert installed == (ROOT / name).read_bytes(), f'{destination} is not the packaged kernel'
            backup = destination.replace('.elf', '.old.elf')
            assert dump(disk, backup, directory / 'got') == old[destination], f'{backup} is not the kernel it replaced'
        subprocess.run(['e2fsck', '-fn', str(disk)], check=True, capture_output=True)
        print('brm kernel package: new kernels installed, old ones kept as *.old.elf, filesystem clean')


if __name__ == '__main__':
    main()
