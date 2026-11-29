#!/usr/bin/env python3
"""Packs the assets of ~/BS_Rasing into build/bsracing.bpk: every car as separate parts (body, four wheels, spoiler),
scenery models and the sounds. Also writes d/cars.bin with the node transforms (see apps/bsracing.c)."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import numpy as np
import bpaklib as b

src = os.path.expanduser(sys.argv[1] if len(sys.argv) > 1 else '~/BS_Rasing/assets')
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'build', 'bsracing.bpk')
entries = {}
CARS = ['race', 'race_future', 'sedan_sports', 'vehicle-truck-red', 'vehicle-truck-yellow']
PARTS = ['body', 'wheel-front-left', 'wheel-front-right', 'wheel-back-left', 'wheel-back-right', 'spoiler']
table = struct.pack('<I', len(CARS))
for ci, name in enumerate(CARS):
    path = f'{src}/vehicles/{name}.glb'
    g = b.Gltf(path)
    nodes = g.js['nodes']
    parent = {c: i for i, n in enumerate(nodes) for c in n.get('children', [])}
    world = {}
    def wm(i):
        if i not in world:
            world[i] = (wm(parent[i]) if i in parent else np.eye(4)) @ b.node_local(nodes[i])
        return world[i]
    table += struct.pack('<f', 1.0)
    for pname in PARTS:
        idx = [i for i, n in enumerate(nodes) if n.get('name') == pname and 'mesh' in n]
        if not idx:
            table += struct.pack('<I12f', 0, *([0.0] * 12))
            continue
        ni = idx[0]
        mesh, tex = b.build_model(path, f'car{ci}', max_tris=4000, tex_size=128, node_filter=[ni], keep_local=True)
        entries[f'm/car{ci}_{PARTS.index(pname)}.bmsh'] = mesh
        for tn, data in tex.items():
            entries[f't/{tn}.btex'] = data
        M = wm(ni)
        table += struct.pack('<I12f', 1, *[float(v) for v in M[:3, :4].reshape(-1)])
    print('car', ci, name)
entries['d/cars.bin'] = table
for n in ['tree', 'building', 'cone']:
    mesh, tex = b.build_model(f'{src}/environment/{n}.glb', f'env_{n}', max_tris=700, tex_size=64)
    entries[f'm/{n}.bmsh'] = mesh
    for tn, data in tex.items():
        entries[f't/{tn}.btex'] = data
CITY = [('building-small-a', 'city/building-small-a.glb'), ('building-small-b', 'city/building-small-b.glb'), ('building-small-c', 'city/building-small-c.glb'),
        ('building-small-d', 'city/building-small-d.glb'), ('building-garage', 'city/building-garage.glb'), ('building-commercial', 'environment/building.glb')]
for i, (n, rel) in enumerate(CITY):
    mesh, tex = b.build_model(f'{src}/{rel}', f'city{i}', max_tris=900, tex_size=64)
    entries[f'm/city{i}.bmsh'] = mesh
    for tn, data in tex.items():
        entries[f't/{tn}.btex'] = data
for n, secs in [('engine', 0), ('skid', 0), ('brake', 0), ('impact', 0), ('music', 45)]:
    entries[f's/{n}.bsnd'] = b.sound_entry(f'{src}/audio/{n}.wav', rate=22050, max_seconds=secs)
os.makedirs(os.path.dirname(out), exist_ok=True)
print(b.write_pack(out, entries), 'entries,', os.path.getsize(out) // 1024, 'KB ->', out)
