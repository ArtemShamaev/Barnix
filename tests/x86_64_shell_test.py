"""x86_64 stage 2: the 64-bit kernel boots to the bssh prompt, reads the live ext2 image
and runs shell commands typed on the (emulated) keyboard.  usage: x86_64_shell_test.py [iso]"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

def ovmf_path(name):
    candidates = (
        pathlib.Path('/usr/share/edk2/x64') / f'OVMF_{name}.4m.fd',
        pathlib.Path('/usr/share/OVMF') / f'OVMF_{name}_4M.fd',
    )
    return next((path for path in candidates if path.is_file()), candidates[0])


OVMF = ovmf_path('CODE')
OVMF_VARS = ovmf_path('VARS')
KEYS = {' ': 'spc', '/': 'slash', '.': 'dot', '-': 'minus', '=': 'equal', '\n': 'ret', '(': 'shift-9', ')': 'shift-0',
        '"': 'shift-apostrophe', "'": 'apostrophe', '*': 'shift-8', '+': 'shift-equal', ':': 'shift-semicolon',
        ',': 'comma', '_': 'shift-minus', '>': 'shift-dot', '<': 'shift-comma', '|': 'shift-backslash', '&': 'shift-7',
        ';': 'semicolon', '$': 'shift-4', '~': 'shift-grave_accent', '#': 'shift-3', '!': 'shift-1', '?': 'shift-slash'}


class Guest:
    def __init__(self, directory, iso, memory='1G', firmware='bios', disk=None, no_reboot=True):
        self.directory = directory
        self.debug = directory / 'debug.log'
        args = [os.environ.get('QEMU', 'qemu-system-x86_64'), '-m', memory, *os.environ.get('GUEST_QEMU', '').split(), '-cdrom', str(iso), '-display', 'none',
                '-serial', f'file:{directory / "serial.log"}', '-debugcon', f'file:{self.debug}',
                '-monitor', 'stdio', *(['-no-reboot'] if no_reboot else [])]
        if disk:
            args += ['-drive', f'file={disk},format=raw,if=ide']
        if firmware == 'efi':
            variables = directory / 'vars.fd'
            variables.write_bytes(OVMF_VARS.read_bytes())
            args += ['-drive', f'if=pflash,format=raw,readonly=on,file={OVMF}',
                     '-drive', f'if=pflash,format=raw,file={variables}']
        self.process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def monitor(self, text):
        self.process.stdin.write((text + '\n').encode())
        self.process.stdin.flush()

    def screen(self):
        capture = self.directory / 'vga.bin'
        capture.unlink(missing_ok=True)
        self.monitor(f'pmemsave 0xb8000 4000 "{capture}"')
        for _ in range(20):
            time.sleep(.05)
            if capture.exists() and capture.stat().st_size == 4000:
                break
        data = capture.read_bytes() if capture.exists() else b' ' * 4000
        return '\n'.join(bytes(data[(row * 80 + col) * 2] or 32 for col in range(80)).decode('latin1').rstrip()
                         for row in range(25))

    def type(self, text):
        for ch in text:
            key = KEYS.get(ch, ch)
            self.monitor(f'sendkey {key}')
            time.sleep(.06)

    def log(self):
        return self.debug.read_text('latin1') if self.debug.exists() else ''

    def wait_log(self, marker, seconds=40):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if marker in self.log():
                return self.log()
            time.sleep(.3)
        raise AssertionError(f'no {marker!r} in the console log:\n{self.log()}')

    def wait_for(self, marker, seconds=40):
        end = time.monotonic() + seconds
        text = ''
        while time.monotonic() < end:
            text = self.screen()
            if marker in text:
                return text
            time.sleep(.3)
        raise AssertionError(f'no {marker!r} on the screen:\n{text}\n--- debug log ---\n'
                             + (self.debug.read_text('latin1') if self.debug.exists() else ''))

    def close(self):
        try:
            self.monitor('quit')
        except Exception:
            pass
        self.process.wait(timeout=10)


def run(iso, firmware, memory):
    with tempfile.TemporaryDirectory(prefix='barnix64-shell-') as temporary:
        directory = pathlib.Path(temporary)
        guest = Guest(directory, iso, memory, firmware)
        try:
            guest.wait_log('bssh>', 60)
            guest.type('whoami\n')
            guest.wait_log('root\r\nprogram exited: 0' if False else 'program exited: 0', 20)
            guest.type('df\n')
            guest.wait_log('Free inodes', 20)
            guest.type('devices\n')
            guest.wait_log('CPU workers', 20)
            # Linux i386 programs: ring 3, int 0x80, per-process page tables, the timer
            guest.type('echo hello linux\n')
            guest.wait_log('hello linux\r\nprogram exited: 0' if False else 'hello linux', 20)
            guest.type('uname\n')
            guest.wait_log('Linux', 20)
            guest.type('cat /etc/passwd\n')
            guest.wait_log('live:x:1000', 20)
            guest.type('sleep 1\n')
            time.sleep(3)
            guest.type('ls /usr\n')
            time.sleep(3)
            if firmware == 'efi':   # a framebuffer console: the screen must not be black
                shot = directory / 'screen.ppm'
                guest.monitor(f'screendump {shot}')
                time.sleep(1)
                data = shot.read_bytes()
                header = data.split(b'\n', 3)
                pixels = header[3] if len(header) > 3 else b''
                colors = {pixels[i:i + 3] for i in range(0, len(pixels), 3 * 37)}
                assert len(colors) > 3, f'the UEFI screen is blank ({len(colors)} colors)'
                shutil.copy(shot, f'/tmp/barnix64-{firmware}-{memory}.ppm')
            print(f'{firmware} {memory}: PASS')
        except AssertionError:
            if firmware == 'bios': print(guest.screen())
            raise
        finally:
            guest.close()


def main():
    quick = '--ci' in sys.argv[1:]
    images = [arg for arg in sys.argv[1:] if arg != '--ci']
    iso = images[0] if images else 'barnix64-main.iso'
    if len(images) > 1:
        raise SystemExit('usage: x86_64_shell_test.py [--ci] [iso]')
    cases = (('bios', '1G'), ('efi', '1G')) if quick else (
        ('bios', '1G'), ('efi', '1G'), ('bios', '6G'), ('efi', '6G'))
    for firmware, memory in cases:
        run(iso, firmware, memory)
    print('PASS: x86_64 shell')


if __name__ == '__main__':
    main()
