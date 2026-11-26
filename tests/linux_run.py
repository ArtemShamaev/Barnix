"""Run Linux programs from a folder in Barnix (QEMU) and print their output.

    python3 tests/linux_run.py ROOT 'command args' ['command' ...]

ROOT (for example made by scripts/debian_packages.py) becomes the ext2
module of kernel-test.elf; each command runs as in the shell, its output and
"[exit N]" come back through the debug console.
"""
import os
import pathlib
import subprocess
import sys
import tempfile


def run(root, commands, memory=os.environ.get('MEMORY', '1024M'), timeout=300, trace=False):
    with tempfile.TemporaryDirectory(prefix='barnix-linux-run-') as temporary:
        directory = pathlib.Path(temporary)
        (pathlib.Path(root) / 'linux-run.txt').write_text('\n'.join(commands) + '\n')
        image = directory / 'root.img'
        used = int(subprocess.run(['du', '-sk', '--apparent-size', str(root)], capture_output=True,
                                  text=True, check=True).stdout.split()[0])
        with image.open('wb') as stream:
            stream.truncate((used * 1024 * 3 // 2 + (16 << 20)) & ~1023)
        subprocess.run(['mke2fs', '-q', '-t', 'ext2', '-F', '-b', '1024', '-I', '128', '-O', 'none,filetype',
                        '-d', str(root), str(image)], check=True)
        debug = directory / 'debug.log'
        try:
            result = subprocess.run([
            'qemu-system-i386', '-m', memory, '-kernel', 'kernel-test.elf',
            *(['-accel', 'kvm'] if os.access('/dev/kvm', os.W_OK) else []),
            '-initrd', str(image), '-append', 'linux-selftest linux-run' + (' linux-trace' if trace else ''),
            '-display', 'none', '-serial', 'none', '-monitor', 'none', '-no-reboot',
            '-debugcon', f'file:{debug}', '-global', 'isa-debugcon.iobase=0xe9',
            '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04',
            ], capture_output=True, timeout=timeout)
            code = result.returncode
        except subprocess.TimeoutExpired:
            code = 'timeout'
        text = debug.read_text(errors='replace')
        lines = [line for line in text.splitlines() if not (len(line) == 5 and line.startswith('S'))]
        return code, '\n'.join(lines)


if __name__ == '__main__':
    trace = '--trace' in sys.argv
    arguments = [a for a in sys.argv[1:] if a != '--trace']
    code, output = run(arguments[0], arguments[1:], trace=trace, timeout=int(os.environ.get('TIMEOUT', 300)))
    print(output[-20000:])
    print('qemu exit', code)
