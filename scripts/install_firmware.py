"""Put distributable Wi-Fi firmware into a Barnix ext2 image (/lib/firmware).

wifi_iwl.c drives the card of the user's laptop (iwlwifi "So" family, Intel
AX201 CNVi). Intel's firmware may be redistributed unmodified with its licence
(linux-firmware, LICENCE.iwlwifi_firmware); it is taken from the host.
The Realtek RTL8821CE firmware is staged for its future PCIe driver; the
firmware alone does not make the card usable. BARNIX_NO_FIRMWARE=1 omits both.
"""
import os
import pathlib
import subprocess
import tempfile

FIRMWARE = (
    ('iwlwifi-so-a0-hr-b0-89.ucode', (pathlib.Path('/lib/firmware/intel/iwlwifi'), pathlib.Path('/lib/firmware')),
     pathlib.Path('/usr/share/licenses/linux-firmware-intel/LICENCE.iwlwifi_firmware')),
    ('rtw8821c_fw.bin', (pathlib.Path('/lib/firmware/rtw88'),),
     pathlib.Path('/usr/share/licenses/linux-firmware-realtek/LICENCE.rtlwifi_firmware.txt')),
)


def sources(temporary, only=None):
    """Yield (destination, source) pairs, decompressing host .zst files."""
    if os.environ.get('BARNIX_NO_FIRMWARE'):
        return
    for name, search, licence in FIRMWARE:
        if only is not None and name not in only:
            continue
        source = next((d / name for d in search if (d / name).is_file()), None)
        packed = next((d / (name + '.zst') for d in search if (d / (name + '.zst')).is_file()), None)
        if not source and packed:
            source = pathlib.Path(temporary) / name
            with source.open('wb') as out:
                subprocess.run(['zstd', '-dc', str(packed)], check=True, stdout=out)
        if not source or not licence.is_file():
            continue
        directory = '/lib/firmware/rtw88' if name == 'rtw8821c_fw.bin' else '/lib/firmware'
        yield f'{directory}/{name}', source
        # Barnix ext2 importer accepts names up to 23 bytes per component.
        licence_name = 'LICENCE.rtw88' if name == 'rtw8821c_fw.bin' else licence.name
        yield f'/lib/firmware/{licence_name}', licence


def install(image, only=None):
    if os.environ.get('BARNIX_NO_FIRMWARE'):
        return False

    def debug(command):
        return subprocess.run(['debugfs', '-w', '-R', command, str(image)], check=True, capture_output=True, text=True)
    done = []
    with tempfile.TemporaryDirectory(prefix='barnix-firmware-') as temporary:
        for destination, source in sources(temporary, only):
            for directory in ('/lib', '/lib/firmware', '/lib/firmware/rtw88') if '/rtw88/' in destination else ('/lib', '/lib/firmware'):
                if 'Inode:' not in debug(f'stat {directory}').stdout:
                    debug(f'mkdir {directory}')
            debug(f'rm {destination}')
            if 'Allocated inode:' not in debug(f'write "{source}" {destination}').stdout:
                raise RuntimeError(f'cannot write {destination}')
            if destination.endswith(('.ucode', '.bin')):
                done.append(pathlib.Path(destination).name)
    print('Wi-Fi firmware:', ', '.join(done) if done else 'not found on this computer')
    return bool(done)


if __name__ == '__main__':
    import sys
    install(pathlib.Path(sys.argv[1]))
