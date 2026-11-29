"""Bakes Breachline's first-person arms (sleeves, gloves, fingers) into apps/breachline_arms.bin (run by Blender):
  blender -b -P scripts/breachline_arms.py -- <Breachline>/game/assets apps/breachline_arms.bin
The arms are sampled from the soldier's Aim pose in the frame of the `gun` bone, which is the frame the weapon
models of breachline_models.py are in, so the same transform that places a weapon places its hands.
Models (same layout as breachline_models.bin), T team first then CT, each: 0 = both hands on a long gun, 1 = pistol (right hand + the mirrored
support hand, like Godot's aim_modifier), 2 = right hand only (knife, grenades, bomb)."""
import bpy, sys, struct, math, os
import numpy as np
import mathutils

argv = sys.argv[sys.argv.index('--') + 1:]
ASSETS, OUT = argv[0], argv[1]
PARTS = ['Soldier_Body', 'Soldier_Hands']   # Soldier_Gear holds the team armband: a blue slab right in front of the camera
ARM_BONES = ('upperarm', 'forearm', 'hand', 'finger', 'thumb')
TRIS = {'Soldier_Hands': 1000, 'Soldier_Body': 420, 'Soldier_Gear': 160}   # per arm, each source mesh on its own
MIRROR_SHIFT = (-0.052, 0.014, 0.0)   # aim_modifier.gd: support hand of a two-handed pistol grip


def base_color_images(obj):
    out = []
    for slot in obj.material_slots:
        mat = slot.material
        img, fac = None, (1, 1, 1, 1)
        if mat and mat.node_tree:
            for n in mat.node_tree.nodes:
                if n.type == 'BSDF_PRINCIPLED':
                    bc = n.inputs['Base Color']
                    fac = tuple(bc.default_value)
                    if bc.links and bc.links[0].from_node.type == 'TEX_IMAGE':
                        im = bc.links[0].from_node.image
                        if im:
                            w, h = im.size
                            img = (np.array(im.pixels[:], dtype=np.float32).reshape(h, w, 4), w, h)
        out.append((img, fac))
    return out


def vertex_albedo(obj):
    me = obj.data
    imgs = base_color_images(obj)
    acc = np.zeros((len(me.vertices), 3))
    cnt = np.zeros(len(me.vertices))
    uv = me.uv_layers.active.data if me.uv_layers.active else None
    for poly in me.polygons:
        img, fac = imgs[poly.material_index] if poly.material_index < len(imgs) else (None, (1, 1, 1, 1))
        for li in poly.loop_indices:
            v = me.loops[li].vertex_index
            c = np.array(fac[:3])
            if img is not None and uv is not None:
                arr, w, h = img
                u, vv = uv[li].uv
                px = arr[min(h - 1, max(0, int((vv % 1.0) * h))), min(w - 1, max(0, int((u % 1.0) * w)))]
                c = c * px[:3]
            acc[v] += c
            cnt[v] += 1
    cnt[cnt == 0] = 1
    return np.clip(acc / cnt[:, None], 0, 1) ** (1 / 2.2)


def pack(tris, colors, frames, shades, bmin, bsize):
    used = sorted(set(i for t in tris for i in t))
    remap = {v: k for k, v in enumerate(used)}
    tris = [tuple(remap[i] for i in t) for t in tris]
    colors = [colors[i] for i in used]
    frames = [f[used] for f in frames]
    shades = [s[used] for s in shades]
    nv = len(used)
    b = struct.pack('<III3f3f', nv, len(tris), len(frames), *bmin, *bsize)
    b += struct.pack('<%dI' % nv, *[int(c[0] * 255) << 16 | int(c[1] * 255) << 8 | int(c[2] * 255) for c in colors])
    ind = np.array(tris, dtype=np.uint16).reshape(-1)
    b += ind.tobytes()
    if len(ind) % 2:
        b += b'\0\0'
    for f, s in zip(frames, shades):
        q = np.clip((f - bmin) / bsize * 65535.0 + 0.5, 0, 65535).astype(np.uint16).reshape(-1)
        b += q.tobytes()
        if len(q) % 2:
            b += b'\0\0'
        sb = np.clip(s * 255, 0, 255).astype(np.uint8).tobytes()
        b += sb + b'\0' * ((4 - len(sb) % 4) % 4)
    return b


def merged(parts):
    P = np.concatenate([p[0] for p in parts])
    N = np.concatenate([p[1] for p in parts])
    A = np.concatenate([p[2] for p in parts])
    T, base = [], 0
    for p in parts:
        T += [(a + base, b + base, c + base) for a, b, c in p[3]]
        base += len(p[0])
    return P, N, A, T


def decimated(P, N, A, T, tris):
    me = bpy.data.meshes.new('a')
    me.from_pydata([tuple(v) for v in P], [], T)
    me.update()
    ob = bpy.data.objects.new('a', me)
    bpy.context.scene.collection.objects.link(ob)
    mod = ob.modifiers.new('dec', 'DECIMATE')
    mod.ratio = min(1.0, tris / max(len(T), 1))
    d2 = bpy.context.evaluated_depsgraph_get()
    dm = bpy.data.meshes.new_from_object(ob.evaluated_get(d2))
    kd = mathutils.kdtree.KDTree(len(P))
    for i, v in enumerate(P):
        kd.insert(v, i)
    kd.balance()
    DP = np.array([v.co[:] for v in dm.vertices])
    col = np.zeros((len(DP), 3))
    nn = np.zeros((len(DP), 3))
    for i, v in enumerate(dm.vertices):
        _, j, _ = kd.find(v.co)
        col[i] = np.maximum(A[j], 0.2)   # black gloves would read as one flat blob; lift them a little
        nn[i] = N[j]
    dt = []
    for p in dm.polygons:
        vs = list(p.vertices)
        for k in range(1, len(vs) - 1):
            dt.append((vs[0], vs[k], vs[k + 1]))
    return DP, nn, col, dt


def join(*items):
    P = np.concatenate([i[0] for i in items]); N = np.concatenate([i[1] for i in items]); A = np.concatenate([i[2] for i in items])
    T, base = [], 0
    for i in items:
        T += [(a + base, b + base, c + base) for a, b, c in i[3]]
        base += len(i[0])
    return P, N, A, T


def mirrored(a):
    P, N, A, T = a
    P2 = P.copy(); N2 = N.copy()
    P2[:, 0] = -P[:, 0] + MIRROR_SHIFT[0]
    P2[:, 1] += MIRROR_SHIFT[1]
    N2[:, 0] = -N[:, 0]
    return P2, N2, A, [(a_, c_, b_) for a_, b_, c_ in T]   # the mirror flips the winding


def build(a):
    P, N, A, T = a
    # weapon-frame axes: x right, y muzzle, z up  ->  x right, y up, -z muzzle (the same conversion as the weapons)
    Q = np.stack([P[:, 0], P[:, 2], -P[:, 1]], axis=1)
    Nq = np.stack([N[:, 0], N[:, 2], -N[:, 1]], axis=1)
    Nq /= np.maximum(np.linalg.norm(Nq, axis=1)[:, None], 1e-6)
    Lh = np.array([0.45, 0.82, 0.35]); Lh /= np.linalg.norm(Lh)
    sh = 0.45 + 0.55 * np.clip(Nq @ Lh, 0, 1)
    used = sorted(set(i for t in T for i in t))
    bmin = Q[used].min(axis=0) - 0.005
    bsize = Q[used].max(axis=0) - bmin + 0.01
    print('arm model verts', len(used), 'tris', len(T), 'bbox', bmin.round(3), bsize.round(3))
    return pack(T, A, [Q], [sh], bmin, bsize)


def bake(glb):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=glb)
    arm = [o for o in bpy.data.objects if o.type == 'ARMATURE'][0]
    arm.animation_data.action = bpy.data.actions['Aim']
    bpy.context.scene.frame_set(0)
    dg = bpy.context.evaluated_depsgraph_get()
    Gi = (arm.matrix_world @ arm.pose.bones['gun'].matrix).inverted()   # world -> weapon frame (x right, y muzzle, z up)

    side = {'R': [], 'L': []}   # per side: list of (P, N, albedo, tris) per source mesh
    side_names = {'R': [], 'L': []}
    for name in PARTS:
        o = bpy.data.objects[name]
        alb = vertex_albedo(o)
        names = [vg.name for vg in o.vertex_groups]
        ev = o.evaluated_get(dg)
        me = ev.to_mesh()
        assert len(me.vertices) == len(o.data.vertices)
        for s in ('R', 'L'):
            keep = np.zeros(len(me.vertices), dtype=bool)
            for i, v in enumerate(o.data.vertices):
                if not v.groups:
                    continue
                g = max(v.groups, key=lambda e: e.weight)
                n = names[g.group]
                keep[i] = n.endswith('_' + s) and n.startswith(ARM_BONES)
            P = np.array([(Gi @ (o.matrix_world @ v.co))[:] for v in me.vertices])
            N = np.array([(Gi.to_3x3() @ (o.matrix_world.to_3x3() @ v.normal))[:] for v in me.vertices])
            T = []
            for p in me.polygons:
                vs = list(p.vertices)
                if all(keep[i] for i in vs):
                    for k in range(1, len(vs) - 1):
                        T.append((vs[0], vs[k], vs[k + 1]))
            if T:
                side[s].append((P, N, alb, T))
                side_names[s].append(name)
            print(name, s, 'kept verts', int(keep.sum()), 'tris', len(T))
        ev.to_mesh_clear()

    arms = {}
    for s in ('R', 'L'):
        pieces = [decimated(P, N, A, T, TRIS[nm]) for (P, N, A, T), nm in zip(side[s], side_names[s])]
        arms[s] = join(*pieces)
        print('arm', s, 'verts', len(arms[s][0]), 'tris', len(arms[s][3]))
    return arms


blobs = []
for team in ('soldier_t.glb', 'soldier_ct.glb'):   # index = team * 3 + kind
    arms = bake(os.path.join(ASSETS, team))
    blobs += [build(join(arms['R'], arms['L'])), build(join(arms['R'], mirrored(arms['R']))), build(arms['R'])]
head = struct.pack('<I', len(blobs))
off = 4 + 4 * len(blobs)
offs, body = [], b''
for b in blobs:
    offs.append(off + len(body))
    body += b + b'\0' * ((4 - len(b) % 4) % 4)
open(OUT, 'wb').write(head + struct.pack('<%dI' % len(blobs), *offs) + body)
print('wrote', OUT, len(head) + 4 * len(blobs) + len(body), 'bytes')
