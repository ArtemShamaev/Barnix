"""A Debian game runs in Barnix as it is: brm installs LTris from a local
repository (scripts/debian_packages.py) with the X server, the window
manager and the ALSA plugin it adds for graphical programs; typing the
game's name in bssh starts it on the whole screen through x. The screen
is checked in a screenshot, sound in QEMU's recording of an HD Audio card
(a WAV of the game played through /dev/dsp)."""
import array
import functools
import http.server
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, str(pathlib.Path('scripts').resolve()))
sys.path.insert(0, str(pathlib.Path('tests').resolve()))
from debian_packages import build_repository
from qemu_shell import run

APPS = {'ltris': ('games', 'LTris')}


def ppm_colors(path):
    """How many different colors a PPM screenshot has (a game: many)."""
    data = path.read_bytes()
    fields, at = [], 0
    while len(fields) < 4:
        while data[at:at + 1].isspace():
            at += 1
        end = at
        while not data[end:end + 1].isspace():
            end += 1
        fields.append(data[at:end])
        at = end
    pixels = data[at + 1:]
    return len({pixels[i:i + 3] for i in range(0, len(pixels), 3 * 97)})


def loud_seconds(path):
    """Seconds of the recording that are not silence."""
    raw = path.read_bytes()
    data = raw.find(b'data') + 8
    samples = array.array('h', raw[data:data + (len(raw) - data) // 4 * 4])
    window = 2 * 4800
    return sum(1 for i in range(0, len(samples), window)
               if max((abs(s) for s in samples[i:i + window]), default=0) > 1000) / 10


with tempfile.TemporaryDirectory(prefix='barnix-games-') as temporary:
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
    subprocess.run(['truncate', '-s', '1536M', str(disk)], check=True)
    subprocess.run(['resize2fs', '-f', str(disk)], check=True, capture_output=True)
    subprocess.run(['python3', 'scripts/install_apps.py', str(disk)], check=True)
    shot, early = directory / 'game.ppm', directory / 'early.ppm'
    sound = directory / 'sound.wav'
    try:
        run(disk, directory, [
            (f'brm set-repo http://10.0.2.2:{port}', ''),
            ('brm -Sy', ''),
            ('brm -S --noconfirm ltris', 'Done.'),
            ('cat /usr/share/games/ltris2/themes/Standard/s_tetris.wav > /dev/dsp', ''),
            # The game itself: full screen, keys go to it; Ctrl+Alt+Backspace ends it.
            # The first start makes the font cache: give it a minute.
            ('ltris2', '', ('sleep:30', f'shot:{early}', 'sleep:30', 'ret', 'sleep:2', 'ret', 'sleep:3', 'left',
                           'spc', 'sleep:3', f'shot:{shot}', 'ctrl-alt-backspace'), 'bssh>'),
        ], command_timeout=900, memory='1024M',
            extra_args=['-audiodev', f'wav,id=snd,out.frequency=48000,path={sound}',
                        '-device', 'intel-hda', '-device', 'hda-output,audiodev=snd'])
    finally:
        server.shutdown()
    colors = ppm_colors(shot)
    if colors <= 50:
        shutil.copyfile(early, '/tmp/barnix-games-early.ppm'); shutil.copyfile(shot, '/tmp/barnix-games-shot.ppm')
    assert colors > 50, f'the game screen has {colors} colors (after 30 s: {ppm_colors(early)})'
    loud = loud_seconds(sound)
    assert loud >= 0.3, f'{loud} s of sound'
    subprocess.run(['e2fsck', '-fn', str(disk)], check=True, capture_output=True)
print(f'Debian LTris ran full screen in Barnix: {colors} colors on screen, {loud} s of sound')
