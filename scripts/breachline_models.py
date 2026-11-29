"""Converts Breachline's soldier and weapon .glb models into apps/breachline_models.bin (run by Blender):
  blender -b -P scripts/breachline_models.py -- <Breachline>/game/assets apps/breachline_models.bin
Soldiers are decimated, textures are baked into vertex colors and the real animations (Aim, Run, Fire,
CrouchIdle) are sampled into vertex-position frames. Weapons are decimated and merged.
Layout (little endian): u32 model count, u32 offsets[count]; each model:
  u32 nverts, u32 ntris, u32 nframes, f32 bmin[3], f32 bsize[3],
  u32 colors[nverts] (0x00RRGGBB albedo), u16 indices[ntris*3] (padded to 4 bytes),
  per frame: u16 pos[nverts*3] (padded), u8 shade[nverts] (padded)."""
import bpy, sys, struct, math, os
import numpy as np
import mathutils

argv = sys.argv[sys.argv.index('--') + 1:]
ASSETS, OUT = argv[0], argv[1]
LIGHT = mathutils.Vector((0.45, -0.35, 0.82)).normalized()   # in model space (x right, y forward, z up)

def wipe():
    bpy.ops.wm.read_factory_settings(use_empty=True)

def base_color_images(obj):
    """Per material slot: (pixels HxWx4 float array or None, factor rgba)."""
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
    acc = np.zeros((len(me.vertices), 3), dtype=np.float64)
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
            acc[v] += c; cnt[v] += 1
    cnt[cnt == 0] = 1
    col = acc / cnt[:, None]
    col = np.clip(col, 0, 1) ** (1 / 2.2)   # linear to display
    return col

def decimate_to(obj, tris):
    dg = bpy.context.evaluated_depsgraph_get()
    for m in obj.modifiers:
        m.show_viewport = False
    n = len(obj.data.polygons)
    tri_count = sum(len(p.vertices) - 2 for p in obj.data.polygons)
    mod = obj.modifiers.new('dec', 'DECIMATE')
    mod.ratio = min(1.0, tris / max(tri_count, 1))
    dg.update()
    ev = obj.evaluated_get(dg)
    me = bpy.data.meshes.new_from_object(ev)
    obj.modifiers.remove(mod)
    for m in obj.modifiers:
        m.show_viewport = True
    return me

def triangulate(me):
    import bmesh
    bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(me); bm.free()

def pack(nv, tris, colors, frames, shades, bmin, bsize):
    used = sorted(set(i for t in tris for i in t))
    remap = {v: k for k, v in enumerate(used)}
    tris = [tuple(remap[i] for i in t) for t in tris]
    colors = [colors[i] for i in used]
    frames = [f[used] for f in frames]
    shades = [sh[used] for sh in shades]
    nv = len(used)
    b = struct.pack('<III3f3f', nv, len(tris), len(frames), *bmin, *bsize)
    b += struct.pack('<%dI' % nv, *[int(c[0] * 255) << 16 | int(c[1] * 255) << 8 | int(c[2] * 255) for c in colors])
    ind = np.array(tris, dtype=np.uint16).reshape(-1)
    b += ind.tobytes()
    if len(ind) % 2: b += b'\0\0'
    for f, s in zip(frames, shades):
        q = np.clip((f - bmin) / bsize * 65535.0 + 0.5, 0, 65535).astype(np.uint16).reshape(-1)
        b += q.tobytes()
        if len(q) % 2: b += b'\0\0'
        sb = np.clip(s * 255, 0, 255).astype(np.uint8).tobytes()
        b += sb + b'\0' * ((4 - len(sb) % 4) % 4)
    return b

def soldier(path, tris_list):
    wipe()
    bpy.ops.import_scene.gltf(filepath=path)
    arm = [o for o in bpy.data.objects if o.type == 'ARMATURE'][0]
    meshes = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith('Soldier_')]
    for o in bpy.data.objects:
        o.select_set(False)
    # per-part albedo before joining
    for o in meshes:
        o['alb'] = None
    cols = []
    offs = 0
    albs = {o.name: vertex_albedo(o) for o in meshes}
    # join
    bpy.context.view_layer.objects.active = meshes[0]
    order = [o.name for o in meshes]
    for o in meshes: o.select_set(True)
    bpy.ops.object.join()
    src = bpy.context.view_layer.objects.active
    alb = np.concatenate([albs[n] for n in order])
    assert len(alb) == len(src.data.vertices), (len(alb), len(src.data.vertices))
    dg = bpy.context.evaluated_depsgraph_get()
    # rest pose: no action
    arm.animation_data.action = None
    bpy.context.scene.frame_set(1)
    blobs_out = []
    for tris in tris_list:
      blobs_out.append(soldier_lod(src, arm, alb, tris))
    return blobs_out

def soldier_lod(src, arm, alb, tris):
    dg = bpy.context.evaluated_depsgraph_get()
    arm.animation_data.action = None
    bpy.context.scene.frame_set(1)
    me = decimate_to(src, tris)
    triangulate(me)
    dec = bpy.data.objects.new('dec', me)
    bpy.context.scene.collection.objects.link(dec)
    # copy vertex groups from the nearest original vertices
    kd = mathutils.kdtree.KDTree(len(src.data.vertices))
    for i, v in enumerate(src.data.vertices): kd.insert(v.co, i)
    kd.balance()
    for vg in src.vertex_groups: dec.vertex_groups.new(name=vg.name)
    newcol = np.zeros((len(me.vertices), 3))
    for i, v in enumerate(me.vertices):
        co, j, d = kd.find(v.co)
        newcol[i] = alb[j]
        for g in src.data.vertices[j].groups:
            dec.vertex_groups[g.group].add([i], g.weight, 'REPLACE')
    mod = dec.modifiers.new('arm', 'ARMATURE'); mod.object = arm
    dec.parent = arm
    dec.matrix_world = src.matrix_world
    # sampled poses
    plan = [('Aim', [1]), ('Run', None), ('Fire', None), ('CrouchIdle', [1])]
    poses = []
    for name, fl in plan:
        act = bpy.data.actions[name]
        arm.animation_data.action = act
        f0, f1 = int(act.frame_range[0]), int(act.frame_range[1])
        if name == 'Run': frames = [int(f0 + (f1 - f0) * k / 8) for k in range(8)]
        elif name == 'Fire': frames = [f0 + max(1, (f1 - f0) // 6)]
        else: frames = [f0]
        for f in frames:
            bpy.context.scene.frame_set(f)
            dg = bpy.context.evaluated_depsgraph_get()
            ev = dec.evaluated_get(dg)
            m2 = bpy.data.meshes.new_from_object(ev)
            m2.calc_loop_triangles()
            P = np.array([(dec.matrix_world @ v.co)[:] for v in m2.vertices], dtype=np.float64)
            N = np.array([(dec.matrix_world.to_3x3() @ v.normal)[:] for v in m2.vertices], dtype=np.float64)
            poses.append((P, N))
            bpy.data.meshes.remove(m2)
    # orientation: forward from the rifle (the gun sits in front of the body)
    P0 = poses[0][0]
    gun_idx = [i for i in range(len(P0)) if True]
    arm_world = arm.matrix_world
    # facing: use the hands/gun centroid relative to the hips bone head
    hips = arm.pose.bones['hips'].head if False else None
    ymean_all = P0[:, 1].mean(); xmean = P0[:, 0].mean()
    fx, fy = 0.0, 1.0
    # the rifle muzzle is the vertex farthest from the vertical axis in the horizontal plane
    d = np.hypot(P0[:, 0] - xmean, P0[:, 1] - np.median(P0[:, 1]))
    k = np.argmax(d)
    fx, fy = P0[k, 0] - xmean, P0[k, 1] - np.median(P0[:, 1])
    n = math.hypot(fx, fy); fx /= n; fy /= n
    theta = math.atan2(fy, fx); phi = math.pi / 2 - theta
    cp, sp = math.cos(phi), math.sin(phi)
    def conv(P):
        bx = P[:, 0] * cp - P[:, 1] * sp; by = P[:, 0] * sp + P[:, 1] * cp
        return np.stack([bx, P[:, 2], -by], axis=1)
    frames, shades = [], []
    zmin = P0[:, 2].min()
    for P, N in poses:
        Q = conv(P - np.array([0, 0, 0])); Q[:, 1] -= zmin
        Nq = conv(N)
        L = np.array([LIGHT.x * cp - LIGHT.y * sp, LIGHT.z, -(LIGHT.x * sp + LIGHT.y * cp)])
        L = L / np.linalg.norm(L)
        nn = Nq / np.maximum(np.linalg.norm(Nq, axis=1)[:, None], 1e-6)
        sh = 0.42 + 0.58 * np.clip(nn @ L, 0, 1) * 0.8 + 0.12 * np.clip(nn[:, 1], 0, 1)
        frames.append(Q); shades.append(np.clip(sh, 0, 1))
    allp = np.concatenate(frames)
    bmin = allp.min(axis=0) - 0.01; bsize = allp.max(axis=0) - bmin + 0.02
    tris = [tuple(p.vertices) for p in me.polygons]
    print('soldier lod verts', len(me.vertices), 'tris', len(tris), 'frames', len(frames), 'size', bsize)
    return pack(len(me.vertices), tris, newcol, frames, shades, bmin, bsize)

WEAPONS = ['knife', 'p9', 'hc50', 'viper', 'mpx', 'wasp', 'kr47', 'm5', 'sg12', 'hmg', 'rocket', 'dmr', 'lb338', 'he', 'smoke', 'flash', 'molly']

def weapons(path, tris):
    wipe()
    bpy.ops.import_scene.gltf(filepath=path)
    byid = {}
    for o in bpy.data.objects:
        if o.type != 'MESH' or not o.name.startswith('W_'): continue
        wid = o.name[2:].rsplit('_', 1)[0]
        byid.setdefault(wid, []).append(o)
    print('weapon ids', sorted(byid))
    blobs = []
    for wid in WEAPONS:
        objs = byid.get(wid) or byid.get('p9')
        # world-space vertices of every part, albedo baked first
        parts = []
        for o in objs:
            alb = vertex_albedo(o)
            me = o.data
            m = o.matrix_world
            P = np.array([(m @ v.co)[:] for v in me.vertices])
            N = np.array([(m.to_3x3() @ v.normal)[:] for v in me.vertices])
            T = [tuple(p.vertices) for p in me.polygons]
            parts.append((P, N, alb, T))
        P = np.concatenate([p[0] for p in parts]); N = np.concatenate([p[1] for p in parts]); A = np.concatenate([p[2] for p in parts])
        T = []; base = 0
        for p in parts:
            for t in p[3]:
                for k in range(1, len(t) - 1): T.append((t[0] + base, t[k] + base, t[k + 1] + base))
            base += len(p[0])
        # decimate through a temporary mesh
        me = bpy.data.meshes.new('w'); me.from_pydata([tuple(v) for v in P], [], T); me.update()
        ob = bpy.data.objects.new('w', me); bpy.context.scene.collection.objects.link(ob)
        bpy.context.view_layer.objects.active = ob
        mod = ob.modifiers.new('dec', 'DECIMATE'); mod.ratio = min(1.0, tris / max(len(T), 1))
        dg = bpy.context.evaluated_depsgraph_get(); ev = ob.evaluated_get(dg)
        dm = bpy.data.meshes.new_from_object(ev)
        kd = mathutils.kdtree.KDTree(len(P))
        for i, v in enumerate(P): kd.insert(v, i)
        kd.balance()
        DP = np.array([v.co[:] for v in dm.vertices])
        col = np.zeros((len(DP), 3)); nn = np.zeros((len(DP), 3))
        for i, v in enumerate(dm.vertices):
            co, j, d = kd.find(v.co); col[i] = A[j]
        dm.calc_normals() if hasattr(dm, 'calc_normals') else None
        DN = np.array([v.normal[:] for v in dm.vertices])
        dtris = []
        for p in dm.polygons:
            vs = list(p.vertices)
            for k in range(1, len(vs) - 1): dtris.append((vs[0], vs[k], vs[k + 1]))
        # axes: Blender x right, y muzzle, z up  ->  x right, y up, -z muzzle
        Q = np.stack([DP[:, 0], DP[:, 2], -DP[:, 1]], axis=1)
        Nq = np.stack([DN[:, 0], DN[:, 2], -DN[:, 1]], axis=1)
        Lh = np.array([0.45, 0.82, 0.35]); Lh /= np.linalg.norm(Lh)
        sh = 0.45 + 0.55 * np.clip(Nq @ Lh, 0, 1)
        bmin = Q.min(axis=0) - 0.005; bsize = Q.max(axis=0) - bmin + 0.01
        print(wid, 'verts', len(DP), 'tris', len(dtris), 'size', bsize)
        blobs.append(pack(len(DP), dtris, col, [Q], [sh], bmin, bsize))
    return blobs

blobs = soldier(os.path.join(ASSETS, 'soldier_t.glb'), [4200, 1300, 450]) + soldier(os.path.join(ASSETS, 'soldier_ct.glb'), [4200, 1300, 450])
blobs += weapons(os.path.join(ASSETS, 'weapons.glb'), 2200)
head = struct.pack('<I', len(blobs))
off = 4 + 4 * len(blobs)
offs = []
body = b''
for b in blobs:
    offs.append(off + len(body)); body += b + b'\0' * ((4 - len(b) % 4) % 4)
open(OUT, 'wb').write(head + struct.pack('<%dI' % len(blobs), *offs) + body)
print('wrote', OUT, len(head) + 4 * len(blobs) + len(body), 'bytes')
