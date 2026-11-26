"""The 1000 Hz system timer interrupt runs at boot (BIOS and, when OVMF exists, UEFI).

The kernel measures 100 ms with the TSC delay while interrupts are on and logs
"timer: lapic 1000 Hz, 100 ms = N ticks" to the QEMU debug console (port 0xE9).
"""
import pathlib
import re
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OVMF_CODE = pathlib.Path('/usr/share/edk2/x64/OVMF_CODE.4m.fd')
OVMF_VARS = pathlib.Path('/usr/share/edk2/x64/OVMF_VARS.4m.fd')
LINE = re.compile(r'timer: (lapic|pit) 1000 Hz, 100 ms = (\d+) ticks')


def boot(firmware, directory):
    log = directory / f'{firmware}.log'
    args = ['qemu-system-i386', '-m', '512M', '-boot', 'd', '-drive', f'file={ROOT / "barnix.iso"},media=cdrom,if=ide,index=3',
            '-display', 'none', '-serial', 'none', '-monitor', 'none', '-no-reboot', '-smp', '2',
            '-debugcon', f'file:{log}']
    if firmware == 'uefi':
        args[0] = 'qemu-system-x86_64'   # OVMF is 64-bit firmware; it boots the 32-bit kernel-efi.elf
        variables = directory / 'vars.fd'
        variables.write_bytes(OVMF_VARS.read_bytes())
        args += ['-drive', f'if=pflash,format=raw,readonly=on,file={OVMF_CODE}',
                 '-drive', f'if=pflash,format=raw,file={variables}']
    process = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            time.sleep(0.2)
            text = log.read_text(errors='replace') if log.exists() else ''
            if re.search(r'timer: [^\n]*\n', text):
                return text
            if process.poll() is not None:
                break
        raise AssertionError(f'{firmware}: no timer line in debug log: {text!r}')
    finally:
        process.kill()
        process.wait()


with tempfile.TemporaryDirectory(prefix='barnix-timer-') as temporary:
    directory = pathlib.Path(temporary)
    modes = ['bios']
    if OVMF_CODE.exists() and OVMF_VARS.exists():
        modes.append('uefi')
    else:
        print('uefi: skipped (OVMF not found)')
    for firmware in modes:
        text = boot(firmware, directory)
        match = LINE.search(text)
        assert match, (firmware, text)
        ticks = int(match.group(2))
        assert 50 <= ticks <= 200, (firmware, ticks, text)
        print(f'{firmware}: {match.group(0)}')
print('Timer interrupt test passed')
