import os
"""Shared QEMU VGA/keyboard runner for shell integration tests."""
import subprocess
import time


def run(disk, directory, commands, live_only=False, command_timeout=10, extra_disks=(), extra_args=(),
        halts=False, memory='256M', iso='barnix.iso', qemu='qemu-system-i386'):
    """halts: the last command stops the machine (a panic); returns its screen."""
    args = [qemu, '-m', memory, '-boot', 'd', '-drive', f'file={iso},media=cdrom,if=ide,index=3',
            '-display', 'none', '-serial', 'none', '-monitor', 'stdio', '-no-reboot']
    if disk is not None:
        args += ['-drive', f'file={disk},format=raw,if=ide']
    for index, extra in enumerate(extra_disks, 1):
        args += ['-drive', f'file={extra},format=raw,if=ide,index={index}']
    args += list(extra_args)
    process = subprocess.Popen(
        args,
        stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

    def monitor(command):
        process.stdin.write((command + '\n').encode())
        process.stdin.flush()

    def screen():
        destination = directory / 'vga.bin'
        monitor(f'pmemsave 0xb8000 4000 "{destination}"')
        time.sleep(0.2)
        data = destination.read_bytes()[::2]
        return '\n'.join(data[i:i + 80].decode('ascii', errors='replace').rstrip()
                         for i in range(0, 2000, 80))

    try:
        # GRUB boots the default entry after 1 s and Barnix can reach the shell
        # within seconds, so press keys only while the menu is on screen; a
        # blind Enter would become the first password.
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            time.sleep(0.05)
            try:
                text = screen()
            except FileNotFoundError:
                continue
            if 'RAM only' in text:
                if live_only:
                    monitor('sendkey down')
                    time.sleep(0.1)
                monitor('sendkey ret')
                break
            if 'Booting `Barnix' in text or 'BARNIX' in text or 'starting shell' in text:
                assert not live_only, ('GRUB menu was missed', text)
                break
        time.sleep(3)
        text = screen()
        def send(text):
            for character in text:
                monitor('sendkey '+{' ':'spc','/':'slash','-':'minus'}.get(character,character)+' 1')
                time.sleep(.025)
            monitor('sendkey ret 1');time.sleep(.4)
        prompt_deadline = time.monotonic() + 30
        while not any(marker in text for marker in ('First start:', 'Login:', 'bssh>')) \
                and time.monotonic() < prompt_deadline:
            time.sleep(0.2)
            text = screen()
        if 'First start:' in text:
            for answer in ('rootpw','rootpw','tester','testerpw','testerpw'):
                send(answer)
            text=screen()
        if 'Login:' in text and 'bssh>' not in text:
            send('root');send('rootpw');text=screen()
        deadline = time.monotonic() + 15
        while 'bssh>' not in text and time.monotonic() < deadline:
            time.sleep(0.2)
            text = screen()
        assert 'bssh>' in text, ('Shell did not start', text)
        send('cd /');send('clear')
        for item in commands:
            # An optional third item: keys pressed while the command runs (ctrl-c).
            command, expected = item[0], item[1]
            keys = item[2] if len(item) > 2 else ()
            # An optional fourth item: the prompt that ends the command (None:
            # only the expected text, for a program with its own prompt).
            prompt = item[3] if len(item) > 3 else 'bssh>'

            for character in command:
                key = {' ': 'spc', '.': 'dot', '/': 'slash', '-': 'minus', '_': 'shift-minus',
                       '|': 'shift-backslash', '<': 'shift-comma', '>': 'shift-dot',
                       "'": 'apostrophe', '"': 'shift-apostrophe', '\\': 'backslash',
                       ';': 'semicolon', ':': 'shift-semicolon', '&': 'shift-7', '$': 'shift-4',
                       '(': 'shift-9', ')': 'shift-0', '*': 'shift-8', '+': 'shift-equal', '=': 'equal',
                       ',': 'comma', '{': 'shift-bracket_left', '}': 'shift-bracket_right', '[': 'bracket_left', ']': 'bracket_right',
                       '%': 'shift-5', '#': 'shift-3', '@': 'shift-2', '~': 'shift-grave_accent'}.get(character, character)
                if character.isupper():
                    key = 'shift-' + character.lower()
                monitor(f'sendkey {key} 1')
                time.sleep(0.025)
            monitor('sendkey ret 1')
            if keys:
                time.sleep(2)
                for key in keys:
                    if key.startswith('sleep:'):   # a pause between keys (a program still starting)
                        time.sleep(float(key[6:]))
                        continue
                    if key.startswith('shot:'):    # a screenshot (PPM) at this moment
                        monitor(f'screendump {key[5:]}')
                        time.sleep(0.5)
                        continue
                    if key.startswith('mon:'):     # a monitor command: mouse_move 40 20, mouse_button 1
                        monitor(key[4:])
                        time.sleep(0.2)
                        continue
                    monitor(f'sendkey {key} 100')
                    time.sleep(0.2)
            # ATA flushes and software-emulated Linux tasks can take longer
            # than a fixed one-second delay. Wait for this command's prompt.
            deadline = time.monotonic() + command_timeout
            # An optional fifth item: screenshots (seconds after Enter, PPM path).
            shots = list(item[4]) if len(item) > 4 else []
            started = time.monotonic()
            while True:
                while shots and time.monotonic() - started >= shots[0][0]:
                    monitor(f'screendump {shots.pop(0)[1]}')
                text = screen()
                marker = ('bssh> ' if prompt == 'bssh>' else '') + command
                start = text.rfind(marker)
                current = text[start + len(marker):] if start >= 0 and prompt is None else text[start:] if start >= 0 else text
                if expected in current and (prompt is None or text.rstrip().endswith(prompt)):
                    if os.environ.get('SHELL_SHOW'):   # debugging: each command's screen
                        print('---', command, '\n' + current.rstrip(), flush=True)
                    break
                if halts and expected in text and 'System halted.' in text:
                    break
                # Long output (help) pauses after each page: continue it.
                if '-- more:' in text.rstrip().splitlines()[-1]:
                    monitor('sendkey spc 1')
                if time.monotonic() >= deadline:
                    raise AssertionError((command, expected, text))
                time.sleep(0.1)
        if not halts:
            print('Shell sequence passed')
        monitor('quit')
        process.wait(timeout=5)
        return text
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)
