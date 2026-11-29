#!/usr/bin/env python3
"""Packs the assets of ~/SpaceGun chapters I and II into build/spacegun.bpk (models with animations, textures, sounds, voices)."""
import os, sys, glob
sys.path.insert(0, os.path.dirname(__file__))
import bpaklib as b
src = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else '~/SpaceGun/assets')
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'build', 'spacegun.bpk')
entries = {}
def add_model(name, path, **kw):
    mesh, tex = b.build_model(path, name, **kw)
    entries['m/' + name + '.bmsh'] = mesh
    for tn, data in tex.items():
        entries['t/' + tn + '.btex'] = data
    print('model', name, len(mesh) // 1024, 'KB')
add_model('monster', f'{src}/models/monster.glb', max_tris=2400, tex_size=256, fps=15, keep_clips={'idle', 'walk', 'run', 'attack', 'hit', 'stunned', 'death'})
add_model('doctor', f'{src}/models/doctor.glb', max_tris=2400, tex_size=256, fps=15, keep_clips={'idle', 'talk', 'walk', 'run'})
add_model('engineer', f'{src}/models/engineer.glb', max_tris=2400, tex_size=256, fps=15, keep_clips={'idle', 'talk', 'walk', 'run', 'aim', 'shoot'})
add_model('ship', f'{src}/models/ship.glb', max_tris=3000, tex_size=128)
for d in sorted(os.listdir(f'{src}/props')):
    g = glob.glob(f'{src}/props/{d}/*.gltf')
    if g:
        add_model('prop_' + d.lower(), g[0], max_tris=500, tex_size=128)
for name in ['metal_plate', 'metal_grate_rusty', 'metal_plate_02', 'blue_metal_plate', 'painted_metal_shutter', 'hull', 'rusty_metal_02', 'rock_dark', 'corrugated_iron_02', 'rubber_tiles']:
    p = f'{src}/textures/{name}/diff.jpg'
    if os.path.exists(p):
        from PIL import Image
        entries['t/' + name + '.btex'] = b.tex_entry(Image.open(p), 256)
SKIP = {'menu_music', 'music_combat', 'music_eden', 'music_wreck'}
for f in sorted(glob.glob(f'{src}/audio/*.wav')):
    n = os.path.basename(f)[:-4]
    if n not in SKIP:
        entries['s/' + n + '.bsnd'] = b.sound_entry(f)
for f in sorted(glob.glob(f'{src}/voice/s[12]_*.wav')):
    entries['v/' + os.path.basename(f)[:-4] + '.bsnd'] = b.sound_entry(f)
os.makedirs(os.path.dirname(out), exist_ok=True)
n = b.write_pack(out, entries)
print(n, 'entries,', os.path.getsize(out) // 1024, 'KB ->', out)
