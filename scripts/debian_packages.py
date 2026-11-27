#!/usr/bin/env python3
"""Debian i386 packages for Barnix's Linux ABI.

Downloads the package index of a Debian release, resolves the dependencies of
the asked packages (Depends and Pre-Depends, first installable alternative)
and unpacks the .deb files into a root folder:

    python3 scripts/debian_packages.py ROOT fish bash coreutils

Barnix keeps /lib as a real folder (firmware lives there), so Debian's merged
/usr layout gets symbolic links instead: /lib/ld-linux.so.2 and
/lib/i386-linux-gnu point into /usr/lib. BarnixRepo's build uses resolve()
and unpack() to make brm packages of the same files.
"""
import argparse
import hashlib
import io
import json
import struct
import zlib
import lzma
import os
import pathlib
import re
import subprocess
import tarfile
import urllib.request

MIRROR = 'https://deb.debian.org/debian'
SUITE = 'trixie'
ARCH = 'i386'
CACHE = pathlib.Path(os.environ.get('XDG_CACHE_HOME', pathlib.Path.home() / '.cache')) / 'barnix-debian'
# Never pulled in as dependencies: Barnix has its own init, users and shell
# glue, and these only run maintainer scripts Barnix does not execute.
SKIPPED = {'debconf', 'debconf-2.0', 'init-system-helpers', 'dpkg', 'base-files',
           'usrmerge', 'usr-is-merged', 'sensible-utils', 'adduser', 'passwd', 'login', 'systemd',
           'libpam-modules', 'libpam-runtime', 'install-info', 'man-db', 'ucf'}


# Dependencies a package does not need on Barnix: fish's help pages and
# completion generator (python3, man, groff), ps for its process listing.
OPTIONAL = {'fish': {'python3', 'groff-base', 'man-db', 'procps', 'bsdextrautils'}}
# What Debian takes for granted (Essential packages) that programs here need:
# the terminal descriptions (terminfo) of the console.
EXTRA = {'libc6': ['dash', 'libc-bin', 'netbase'], 'fish': ['ncurses-base'], 'bash': ['ncurses-base'], 'nano': ['ncurses-base'],
         'htop': ['ncurses-base'], 'less': ['ncurses-base'],
         # graphical programs: the X server on /dev/fb0, a full-screen window manager, ALSA into /dev/dsp
         'libx11-6': ['xserver-xorg-core', 'xserver-xorg-video-fbdev', 'xserver-xorg-input-evdev',
                      'matchbox-window-manager', 'libasound2-plugins'],
         'libasound2t64': ['libasound2-plugins']}


def brm_text(name):
    """A C string constant of apps/brm_debian.inc (brm writes the same files)."""
    source = (pathlib.Path(__file__).resolve().parent.parent / 'apps/brm_debian.inc').read_text()
    start = source.index(f'static const char {name}[] =')
    body = source[start:re.compile(r'(?<!\\)"\s*;').search(source, start).end()]   # an unescaped quote, then ;
    text = ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', body))
    return text.replace('\\n', '\n').replace('\\"', '"').encode()


# Packing rules (ADDED, OPTIONAL, left-out files): a new value repacks everything.
FORMAT = 7
# Files Barnix adds to a package: settings that fit the system.
ADDED = {'dash': {'/bin/sh': ('link', '/usr/bin/dash'), '/usr/bin/sh': ('link', 'dash')},
         'fish': {'/etc/fish/conf.d/barnix.fish':
                  b'# Barnix: /usr/bin/git is a Barnix program, not a Linux one;\n'
                  b'# the prompt does not ask it about repositories.\n'
                  b'function fish_vcs_prompt; end\n'},
         'xserver-xorg-core': {'/etc/X11/xorg.conf': brm_text('xorg_config'), '/usr/bin/x': ('exec', brm_text('launcher'))},
         'libasound2-plugins': {'/etc/asound.conf': brm_text('alsa_config')}}


CA_BUNDLE = '/etc/ssl/certs/ca-certificates.crt'


def ca_bundle(certificates):
    return b''.join(c if c.endswith(b'\n') else c + b'\n' for c in certificates)


def fetch(url, path):
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        part = path.with_suffix(path.suffix + '.part')
        with urllib.request.urlopen(url) as response, open(part, 'wb') as out:
            while chunk := response.read(1 << 20):
                out.write(chunk)
        part.rename(path)
    return path


def index(suite=SUITE, arch=ARCH):
    """{name: fields} of every package, with Provides as extra names."""
    path = fetch(f'{MIRROR}/dists/{suite}/main/binary-{arch}/Packages.xz', CACHE / suite / f'Packages-{arch}.xz')
    packages, provides = {}, {}
    for stanza in lzma.decompress(path.read_bytes()).decode().split('\n\n'):
        fields, key = {}, None
        for line in stanza.splitlines():
            if line.startswith(' ') and key:
                fields[key] += '\n' + line
            elif ':' in line:
                key, value = line.split(':', 1)
                fields[key] = value.strip()
        if 'Package' not in fields:
            continue
        packages[fields['Package']] = fields
        for item in fields.get('Provides', '').split(','):
            name = item.split('(')[0].strip()
            if name:
                provides.setdefault(name, fields['Package'])
    return packages, provides


def relations(fields):
    """Alternatives lists of Pre-Depends and Depends: [[name, ...], ...]."""
    result = [[name] for name in EXTRA.get(fields.get('Package'), ())]
    for key in ('Pre-Depends', 'Depends'):
        for group in fields.get(key, '').split(','):
            names = [re.split(r'[\s(:\[]', alternative.strip())[0] for alternative in group.split('|')]
            names = [name for name in names if name]
            if names:
                result.append(names)
    return result


def resolve(names, packages=None, provides=None):
    """The asked packages and everything they depend on, in install order."""
    if packages is None:
        packages, provides = index()
    order, seen = [], set()

    def real(name):
        if name in packages:
            return name
        return provides.get(name)

    def visit(name):
        name = real(name)
        if not name or name in seen or name in SKIPPED:
            return
        seen.add(name)
        for alternatives in relations(packages[name]):
            if any(alternative in SKIPPED or alternative in OPTIONAL.get(name, ()) for alternative in alternatives):
                continue
            chosen = next((real(a) for a in alternatives if real(a) in seen), None) or \
                next((real(a) for a in alternatives if real(a)), None)
            if chosen is None:
                raise KeyError(f'{name}: nothing provides {" | ".join(alternatives)}')
            visit(chosen)
        order.append(name)

    for name in names:
        if not real(name):
            raise KeyError(f'no Debian package {name}')
        visit(name)
    return [packages[name] for name in order]


def download(fields):
    return fetch(f'{MIRROR}/{fields["Filename"]}', CACHE / 'pool' / pathlib.Path(fields['Filename']).name)


def data_members(deb):
    """(TarInfo, bytes or None) of the package's data.tar, in archive order."""
    listing = subprocess.run(['ar', 't', str(deb)], check=True, capture_output=True, text=True).stdout.split()
    member = next(name for name in listing if name.startswith('data.tar'))
    raw = subprocess.run(['ar', 'p', str(deb), member], check=True, capture_output=True).stdout
    if member.endswith('.zst'):
        raw = subprocess.run(['zstd', '-dc'], input=raw, check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(raw)) as archive:
        for info in archive:
            data = archive.extractfile(info).read() if info.isfile() else None
            yield info, data


def unpack(fields, root):
    """Unpacks one package into root; returns the paths it owns."""
    root = pathlib.Path(root)
    owned = []
    for info, data in data_members(download(fields)):
        name = info.name.lstrip('./')
        if not name or name.startswith('usr/share/doc') or name.startswith('usr/share/man') or \
                name.startswith('usr/share/locale') or name.startswith('usr/share/lintian'):
            continue
        target = root / name
        if info.isdir():
            target.mkdir(parents=True, exist_ok=True)
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.is_symlink() or target.exists():
            target.unlink()
        if info.issym():
            target.symlink_to(info.linkname)
        elif info.islnk():
            os.link(root / info.linkname.lstrip('./'), target)
        elif info.isfile():
            target.write_bytes(data)
            target.chmod(info.mode & 0o7777)
        else:
            continue
        owned.append('/' + name)
    return owned


def generated_files(root):
    """Files Debian's maintainer scripts would make (Barnix runs none)."""
    root = pathlib.Path(root)
    mozilla = root / 'usr/share/ca-certificates/mozilla'
    if mozilla.is_dir():
        bundle = root / CA_BUNDLE.lstrip('/')
        bundle.parent.mkdir(parents=True, exist_ok=True)
        bundle.write_bytes(ca_bundle(p.read_bytes() for p in sorted(mozilla.glob('*.crt'))))


def merged_usr_links(root):
    """Debian's paths that go through /lib on a merged-/usr system."""
    root = pathlib.Path(root)
    (root / 'lib').mkdir(exist_ok=True)
    (root / 'bin').mkdir(exist_ok=True)
    links = {'lib/ld-linux.so.2': '/usr/lib/i386-linux-gnu/ld-linux.so.2',
             'lib/i386-linux-gnu': '/usr/lib/i386-linux-gnu'}
    if (root / 'usr/bin/dash').exists():
        links['bin/sh'] = '/usr/bin/dash'
    for name, target in links.items():
        path = root / name
        if not path.is_symlink() and not path.exists():
            path.symlink_to(target)


def chosen_depends(fields, packages, provides, available):
    """The resolved dependencies of one package, as names in available."""
    out = []
    for alternatives in relations(fields):
        if any(a in SKIPPED or a in OPTIONAL.get(fields['Package'], ()) for a in alternatives):
            continue
        for alternative in alternatives:
            name = alternative if alternative in packages else provides.get(alternative)
            if name in available:
                if name not in out and name != fields['Package']:
                    out.append(name)
                break
    return out


def brm_entries(fields, barnix_commands):
    """BPK1 entries of a Debian package: (path, mode, bytes). Links stay
    links (mode 0120777, the target as data); hard links become copies;
    documentation, manuals and translations are left out, and so are
    commands Barnix has itself (its ls, cat, echo stay)."""
    entries, contents, dropped = [], {}, []
    for info, data in data_members(download(fields)):
        name = '/' + info.name.lstrip('./')
        if name == '/' or info.isdir() or any(name.startswith(p) for p in
                ('/usr/share/doc', '/usr/share/man', '/usr/share/locale', '/usr/share/lintian', '/usr/share/info')):
            continue
        if name.startswith('/usr/bin/') and name[9:] in barnix_commands:
            dropped.append(name)
            continue
        if info.issym():
            entries.append((name, 0o120777, info.linkname.encode()))
        elif info.islnk():
            source = contents.get('/' + info.linkname.lstrip('./'))
            if source is not None:
                entries.append((name, 0o100755 if source[1] & 0o111 else 0o100644, source[0]))
        elif info.isfile():
            contents[name] = (data, info.mode)
            entries.append((name, 0o100755 if info.mode & 0o111 else 0o100644, data))
    if fields['Package'] == 'ca-certificates':   # what update-ca-certificates would make
        entries.append((CA_BUNDLE, 0o100644, ca_bundle(e[2] for e in sorted(entries) if e[0].endswith('.crt'))))
    for path, data in ADDED.get(fields['Package'], {}).items():
        entries = [e for e in entries if e[0] != path]   # Barnix's version wins
        if isinstance(data, tuple) and data[0] == 'exec':   # a program (x)
            entries.append((path, 0o100755, data[1]))
        elif isinstance(data, tuple):   # ('link', target)
            entries.append((path, 0o120777, data[1].encode()))
        else:
            entries.append((path, 0o100644, data))
    if fields['Package'] == 'libc6':   # merged /usr: the loader as programs name it
        entries.append(('/lib/ld-linux.so.2', 0o120777, b'/usr/lib/i386-linux-gnu/ld-linux.so.2'))
    return entries, dropped


def write_bpz(path, entries):
    """A brm bundle: "BPZ1", then deflate blocks of a BPK1 stream."""
    stream = bytearray(b'BPK1')
    for name, mode, data in sorted(entries):
        encoded = name.encode()
        if len(encoded) > 255 or '/../' in name:
            raise ValueError(f'unsafe package entry: {name}')
        stream += struct.pack('<HII', len(encoded), mode, len(data)) + encoded + data
    stream += struct.pack('<HII', 0, 0, 0)
    with open(path, 'wb') as out:
        out.write(b'BPZ1')
        for at in range(0, len(stream), 1 << 20):
            packer = zlib.compressobj(9, zlib.DEFLATED, -15)
            raw = bytes(stream[at:at + (1 << 20)])
            packed = packer.compress(raw) + packer.flush()
            out.write(struct.pack('<II', len(raw), len(packed)) + packed)
        out.write(struct.pack('<II', 0, 0))


def build_repository(output, apps, barnix_commands=(), suite=SUITE):
    """brm packages of the apps ({name: (category, description.ru)}) and the
    Debian packages they need (category libs) in output/packages/linux;
    returns index2 lines. Unchanged packages are not packed again."""
    output = pathlib.Path(output)
    target = output / 'packages/linux'
    target.mkdir(parents=True, exist_ok=True)
    state_path = target / 'state.json'
    state = json.loads(state_path.read_text()) if state_path.exists() else {}
    packages, provides = index(suite)
    chosen = resolve(list(apps), packages, provides)
    available = {f['Package'] for f in chosen}
    lines = []
    for fields in chosen:
        name, version = fields['Package'], fields['Version']
        if len(name) > 38 or '|' in version:
            raise ValueError(f'{name}: no brm name for it')
        path = target / f'{name}.bpz'
        old = state.get(name)
        if old and old['version'] == version and old.get('format') == FORMAT and path.exists():
            installed, count = old['installed'], old['files']
        else:
            entries, dropped = brm_entries(fields, set(barnix_commands))
            for d in dropped:
                print(f'  {name}: {d} left out (a Barnix command)')
            write_bpz(path, entries)
            installed = (sum(len(data) for _, _, data in entries) + 1023) // 1024
            count = len(entries)
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        summary = fields.get('Description', name).split('\n')[0].replace('|', '/')[:96]
        category, russian = apps.get(name, ('libs', summary))
        depends = ','.join(chosen_depends(fields, packages, provides, available))
        line = '|'.join([name, version, f'packages/linux/{path.name}', str(path.stat().st_size), digest,
                         summary, russian, category, 'linux', str(installed), str(count), depends])
        state[name] = {'version': version, 'installed': installed, 'files': count, 'format': FORMAT}
        lines.append(line)
        print(f'{name:28} {version:28} {path.stat().st_size:10} bytes')
    state_path.write_text(json.dumps(state, indent=1, ensure_ascii=False))
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('root')
    parser.add_argument('packages', nargs='+')
    parser.add_argument('--suite', default=SUITE)
    arguments = parser.parse_args()
    packages, provides = index(arguments.suite)
    chosen = resolve(arguments.packages, packages, provides)
    for fields in chosen:
        print(fields['Package'], fields['Version'])
        unpack(fields, arguments.root)
    merged_usr_links(arguments.root)
    generated_files(arguments.root)


if __name__ == '__main__':
    main()
