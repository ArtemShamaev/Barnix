#!/usr/bin/env python3
"""Talks to `bnm debug` on a Barnix machine on the same network (Wi-Fi
bring-up without retyping the screen).

Barnix sends "barnix SEQ PART/PARTS\\n" + text as UDP broadcasts to port
47000: a report every 5 seconds (SEQ 0) and answers to commands. Commands go
the other way as broadcasts "barnix-debug SEQ COMMAND" to port 47002,
repeated because broadcasts get lost; Barnix answers each SEQ once.

  wifi_debug.py listen [LOG]        print (and append to LOG) everything heard
  wifi_debug.py send COMMAND...     send one command, print its answer
                                    (report, ping [IP], r32 REG, w32 REG VALUE, rf REG, ...)
  wifi_debug.py session LOG [COMMANDS]
                                    make debug-net: reports for a while, then the
                                    commands (separated by ';'), all into LOG
"""
import socket
import sys
import time

IN_PORT, OUT_PORT = 47000, 47002
last_seq = 0


def home_broadcasts():
    """Broadcast addresses of the main routing table's private networks."""
    import ipaddress
    import subprocess
    found = []
    try:
        lines = subprocess.run(['ip', '-4', 'route', 'show', 'table', 'main', 'scope', 'link'],
                               capture_output=True, text=True, timeout=5).stdout.splitlines()
    except (OSError, subprocess.SubprocessError):
        return found
    for line in lines:
        words = line.split()
        if not words or 'linkdown' in words or '/' not in words[0]:
            continue
        network = ipaddress.ip_network(words[0], strict=False)
        device = words[words.index('dev') + 1] if 'dev' in words else ''
        if network.is_private and not device.startswith(('tun', 'docker', 'br-', 'wg', 'virbr')):
            found.append(str(network.broadcast_address))
    return found


def receiver():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, 'SO_REUSEPORT'):
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(('', IN_PORT))
    return s


def parse(data):
    """(seq, part, parts, text) or None."""
    head, _, text = data.partition(b'\n')
    words = head.split()
    if len(words) != 3 or words[0] != b'barnix' or b'/' not in words[2]:
        return None
    part, parts = words[2].split(b'/')
    return int(words[1]), int(part), int(parts), text.decode('utf-8', 'replace')


def collect(sock, want_seq, timeout):
    """Text of answer want_seq (any SEQ when None) once all parts arrived."""
    pieces, deadline = {}, time.monotonic() + timeout
    while time.monotonic() < deadline:
        sock.settimeout(max(0.05, deadline - time.monotonic()))
        try:
            data, source = sock.recvfrom(4096)
        except socket.timeout:
            break
        got = parse(data)
        if not got:
            continue
        seq, part, parts, text = got
        if want_seq is not None and seq != want_seq:
            continue
        pieces.setdefault(seq, {})[part] = text
        if len(pieces[seq]) == parts:
            return seq, source[0], ''.join(pieces[seq][i] for i in range(1, parts + 1))
    return None


def listen(log):
    sock = receiver()
    print(f'listening on UDP {IN_PORT}', flush=True)
    while True:
        got = collect(sock, None, 3600)
        if not got:
            continue
        seq, source, text = got
        stamp = time.strftime('%H:%M:%S')
        block = f'--- {stamp} from {source} seq {seq}\n{text.rstrip()}\n'
        print(block, flush=True)
        if log:
            with open(log, 'a') as f:
                f.write(block)


def send(command, timeout=15, sock=None, log=None):
    sock = sock or receiver()
    out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    out.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    global last_seq
    # Every command a new number, also two within one tenth of a second:
    # Barnix ignores a number it just answered (a repeated broadcast).
    seq = max(int(time.time() * 10) % 1000000000, last_seq + 1)
    last_seq = seq
    targets = ['255.255.255.255']
    # The home network's own broadcast address: it leaves through the real
    # interface even when a VPN takes 255.255.255.255 and the default route.
    targets += home_broadcasts()
    packet = f'barnix-debug {seq} {command}'.encode()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for target in targets:
            try:
                out.sendto(packet, (target, OUT_PORT))
            except OSError:
                pass
        got = collect(sock, seq, 0.7)
        if got:
            print(got[2].rstrip())
            if log:
                with open(log, 'a') as f:
                    f.write(f'--- {time.strftime("%H:%M:%S")} answer to: {command}\n{got[2].rstrip()}\n')
            return 0
    print(f'no answer to "{command}" in {timeout} s (is `bnm debug` running?)')
    if log:
        with open(log, 'a') as f:
            f.write(f'--- {time.strftime("%H:%M:%S")} no answer to: {command}\n')
    return 1


DEFAULT_COMMANDS = 'report; ping; awake; ping; r32 608; r32 6a0; r32 6a4; r32 3b4; r32 610; r32 700; report'


def session(log, commands):
    """Waits up to 30 s for a periodic report (proof the link works), then
    sends each command; everything goes into log."""
    sock = receiver()
    with open(log, 'a') as f:
        f.write(f'=== session {time.strftime("%Y-%m-%d %H:%M:%S")} commands: {commands}\n')
    print('waiting up to 30 s for a report from Barnix (bnm debug)...', flush=True)
    got = collect(sock, 0, 30)
    with open(log, 'a') as f:
        if got:
            f.write(f'--- periodic report from {got[1]}\n{got[2].rstrip()}\n')
        else:
            f.write('--- no periodic report in 30 s\n')
    print(got[2].rstrip() if got else 'no report heard from Barnix in 30 s', flush=True)
    failures = 0
    for command in [c.strip() for c in commands.split(';') if c.strip()]:
        print(f'> {command}', flush=True)
        failed = send(command, 15, sock, log)
        failures += failed
        if failed and not got and failures == 1:
            print('Barnix does not answer: stopping (is `bnm debug` running, is the VPN off?)')
            break
    print(f'done; log: {log}')
    return 1 if failures else 0


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == 'listen':
        listen(sys.argv[2] if len(sys.argv) > 2 else None)
    elif len(sys.argv) >= 3 and sys.argv[1] == 'session':
        sys.exit(session(sys.argv[2], ' '.join(sys.argv[3:]) or DEFAULT_COMMANDS))
    elif len(sys.argv) >= 3 and sys.argv[1] == 'send':
        sys.exit(send(' '.join(sys.argv[2:])))
    else:
        print(__doc__)
        sys.exit(2)


if __name__ == '__main__':
    main()
