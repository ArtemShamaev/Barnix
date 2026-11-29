"""Barnix asset packer: glTF models (with skeletal and node animation), textures and sounds into one .bpk file.

Formats (little endian), read by apps/bpak.inc:
  BPAK   "BPAK" u32 version(1) u32 count, count x {char name[56]; u32 offset; u32 size}, then the data
  BMSH   mesh: "BMSH" nv nt nparts nbones nclips, f32 bbox[6], parts {char tex[32]; u32 tri_start, tri_count; f32 rgba[4]},
         vertices {f32 p[3], n[3], uv[2]; u8 joints[4], weights[4]} (40 bytes), u16 indices (padded to 4 bytes),
         clips {char name[24]; u32 nframes; f32 fps; u32 loop}, then per clip nframes x nbones x 12 floats (3x4 bone matrices)
  BTEX   texture: "BTEX" u16 w, h, u32 flags (1 = has alpha plane), RGB565 pixels, then w*h alpha bytes when flagged
  BSND   sound: "BSND" u32 rate, u32 frames, G.711 mu-law bytes
"""
import json, math, os, struct, subprocess, sys
import numpy as np
from PIL import Image
import io

# ---------------------------------------------------------------- glTF reading
COMP = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NCOMP = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT2': 4, 'MAT3': 9, 'MAT4': 16}


class Gltf:
    def __init__(self, path):
        self.path = path
        if path.endswith('.glb'):
            d = open(path, 'rb').read()
            jl, _ = struct.unpack('<II', d[12:20])
            self.js = json.loads(d[20:20 + jl])
            off = 20 + jl
            bl, _ = struct.unpack('<II', d[off:off + 8])
            self.buffers = [d[off + 8:off + 8 + bl]]
        else:
            self.js = json.load(open(path))
            self.buffers = []
            for b in self.js.get('buffers', []):
                self.buffers.append(open(os.path.join(os.path.dirname(path), b['uri']), 'rb').read())

    def view_bytes(self, vi):
        v = self.js['bufferViews'][vi]
        b = self.buffers[v.get('buffer', 0)]
        return b[v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']]

    def accessor(self, ai):
        a = self.js['accessors'][ai]
        n = NCOMP[a['type']]
        dt = np.dtype(COMP[a['componentType']])
        if 'bufferView' in a:
            v = self.js['bufferViews'][a['bufferView']]
            raw = self.buffers[v.get('buffer', 0)]
            base = v.get('byteOffset', 0) + a.get('byteOffset', 0)
            stride = v.get('byteStride', 0) or n * dt.itemsize
            if stride == n * dt.itemsize:
                arr = np.frombuffer(raw, dtype=dt, count=a['count'] * n, offset=base).reshape(a['count'], n)
            else:
                arr = np.zeros((a['count'], n), dtype=dt)
                for i in range(a['count']):
                    arr[i] = np.frombuffer(raw, dtype=dt, count=n, offset=base + i * stride)
        else:
            arr = np.zeros((a['count'], n), dtype=dt)
        arr = arr.copy()
        if a.get('normalized') and dt != np.float32:
            arr = arr.astype(np.float32) / (np.iinfo(dt).max if dt.kind == 'i' else np.iinfo(dt).max)
            if dt.kind == 'i':
                arr = np.maximum(arr, -1.0)
        return arr

    def image(self, ii):
        im = self.js['images'][ii]
        if 'uri' in im:
            if im['uri'].startswith('data:'):
                import base64
                return Image.open(io.BytesIO(base64.b64decode(im['uri'].split(',', 1)[1])))
            return Image.open(os.path.join(os.path.dirname(self.path), im['uri']))
        return Image.open(io.BytesIO(self.view_bytes(im['bufferView'])))


def quat_to_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0],
                     [0, 0, 0, 1]], dtype=np.float64)


def trs_to_mat(t, r, s):
    m = quat_to_mat(r)
    m[:3, :3] = m[:3, :3] * np.array(s)[None, :]
    m[:3, 3] = t
    return m


def node_local(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=np.float64).reshape(4, 4).T
    return trs_to_mat(node.get('translation', [0, 0, 0]), node.get('rotation', [0, 0, 0, 1]), node.get('scale', [1, 1, 1]))


def slerp(a, b, t):
    a = np.array(a, dtype=np.float64); b = np.array(b, dtype=np.float64)
    d = float(np.dot(a, b))
    if d < 0:
        b = -b; d = -d
    if d > 0.9995:
        r = a + t * (b - a)
        return r / np.linalg.norm(r)
    th = math.acos(min(1.0, d))
    return (math.sin((1 - t) * th) * a + math.sin(t * th) * b) / math.sin(th)


# ---------------------------------------------------------------- simplification (clustering with quadrics)
def simplify(P, N, UV, J, W, idx, target):
    """Vertex clustering on a grid; every cluster keeps the original vertex nearest to its centroid (so uv, joints and
    weights stay valid). The grid is refined until about `target` triangles remain."""
    nt = len(idx) // 3
    if nt <= target:
        return P, N, UV, J, W, idx
    lo, hi = P.min(0), P.max(0)
    ext = float(np.max(hi - lo)) or 1.0
    best = None
    cells_lo, cells_hi = 2.0, 400.0
    for _ in range(14):
        cells = (cells_lo + cells_hi) * 0.5
        cell = ext / cells
        key = np.floor((P - lo) / cell).astype(np.int64)
        k = key[:, 0] * 1000003 + key[:, 1] * 1009 + key[:, 2]
        uniq, inv = np.unique(k, return_inverse=True)
        tri = inv[idx.reshape(-1, 3)]
        good = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
        count = int(good.sum())
        if count > target:
            cells_hi = cells
        else:
            cells_lo = cells
            best = (uniq, inv, tri[good])
    if best is None:
        cell = ext / 3.0
        key = np.floor((P - lo) / cell).astype(np.int64)
        k = key[:, 0] * 1000003 + key[:, 1] * 1009 + key[:, 2]
        uniq, inv = np.unique(k, return_inverse=True)
        tri = inv[idx.reshape(-1, 3)]
        good = (tri[:, 0] != tri[:, 1]) & (tri[:, 1] != tri[:, 2]) & (tri[:, 0] != tri[:, 2])
        best = (uniq, inv, tri[good])
    uniq, inv, tri = best
    n = len(uniq)
    cen = np.zeros((n, 3)); cnt = np.zeros(n)
    np.add.at(cen, inv, P); np.add.at(cnt, inv, 1)
    cen /= cnt[:, None]
    d = ((P - cen[inv]) ** 2).sum(1)
    order = np.lexsort((d, inv))
    first = np.zeros(n, dtype=np.int64)
    seen = np.full(n, -1, dtype=np.int64)
    for i in order:
        if seen[inv[i]] < 0:
            seen[inv[i]] = i
    first = seen
    key = np.sort(tri, axis=1)
    _, ui = np.unique(key[:, 0].astype(np.int64) * 4000000000 + key[:, 1].astype(np.int64) * 70000 + key[:, 2], return_index=True)
    tri = tri[np.sort(ui)]
    used = np.unique(tri)
    remap = np.full(n, -1, dtype=np.int64)
    remap[used] = np.arange(len(used))
    sel = first[used]
    return P[sel], N[sel], UV[sel], J[sel], W[sel], remap[tri].reshape(-1).astype(np.uint32)


# ---------------------------------------------------------------- textures
def tex_entry(img, max_size, flip=False):
    im = img.convert('RGBA')
    w, h = im.size
    def pot(v):
        p = 1
        while p * 2 <= v:
            p *= 2
        return p
    nw, nh = min(pot(w), max_size), min(pot(h), max_size)
    if (nw, nh) != (w, h):
        im = im.resize((nw, nh), Image.LANCZOS)
    a = np.asarray(im, dtype=np.uint8)
    rgb = a[:, :, :3].astype(np.uint16)
    px = ((rgb[:, :, 0] >> 3) << 11) | ((rgb[:, :, 1] >> 2) << 5) | (rgb[:, :, 2] >> 3)
    alpha = a[:, :, 3]
    has_alpha = bool((alpha < 250).any())
    out = b'BTEX' + struct.pack('<HHI', nw, nh, 1 if has_alpha else 0) + px.astype('<u2').tobytes()
    if has_alpha:
        out += alpha.tobytes()
    return out


# ---------------------------------------------------------------- models
class Model:
    def __init__(self):
        self.textures = {}     # name -> BTEX bytes
        self.mesh = b''


def build_model(path, name, max_tris=2500, tex_size=256, fps=15, keep_clips=None, rename=None, merge_tex=True, keep_names=False, node_filter=None, keep_local=False):
    """Converts one glTF/glb. Returns (bmsh bytes, {texture name: btex bytes})."""
    g = Gltf(path)
    js = g.js
    nodes = js.get('nodes', [])
    parent = {}
    for i, n in enumerate(nodes):
        for c in n.get('children', []):
            parent[c] = i
    def world(local):
        w = [None] * len(nodes)
        def rec(i):
            if w[i] is None:
                w[i] = (rec(parent[i]) if i in parent else np.eye(4)) @ local[i]
            return w[i]
        for i in range(len(nodes)):
            rec(i)
        return w
    local0 = [node_local(n) for n in nodes]
    world0 = world(local0)
    skins = js.get('skins', [])
    anims = js.get('animations', [])
    skinned = bool(skins)
    use_bones = skinned or bool(anims)
    mesh_nodes = [i for i, n in enumerate(nodes) if 'mesh' in n and (node_filter is None or i in node_filter)]
    # bones: the joints of the first skin, or the mesh nodes themselves (rigid parts)
    if skinned:
        joints = skins[0]['joints']
        ibm = g.accessor(skins[0]['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1) if 'inverseBindMatrices' in skins[0] else np.array([np.eye(4)] * len(joints))
        bone_nodes = list(joints); bone_ibm = [ibm[i].astype(np.float64) for i in range(len(joints))]
    elif anims:
        bone_nodes = list(mesh_nodes); bone_ibm = [np.eye(4) for _ in mesh_nodes]
    else:
        bone_nodes = []; bone_ibm = []
    parts = []            # per material: dict
    tex_out = {}
    tex_names = {}
    verts_all = []
    for ni in mesh_nodes:
        node = nodes[ni]
        mesh = js['meshes'][node['mesh']]
        for prim in mesh['primitives']:
            if prim.get('mode', 4) != 4:
                continue
            at = prim['attributes']
            P = g.accessor(at['POSITION']).astype(np.float64)
            N = g.accessor(at['NORMAL']).astype(np.float64) if 'NORMAL' in at else np.tile([0, 1, 0], (len(P), 1)).astype(np.float64)
            UV = g.accessor(at['TEXCOORD_0']).astype(np.float64) if 'TEXCOORD_0' in at else np.zeros((len(P), 2))
            idx = g.accessor(prim['indices']).reshape(-1).astype(np.uint32) if 'indices' in prim else np.arange(len(P), dtype=np.uint32)
            nv = len(P)
            J = np.zeros((nv, 4), dtype=np.uint8); W = np.zeros((nv, 4), dtype=np.float32)
            if skinned and 'JOINTS_0' in at:
                J = g.accessor(at['JOINTS_0']).astype(np.uint8)
                W = g.accessor(at['WEIGHTS_0']).astype(np.float32)
                s = W.sum(1, keepdims=True); s[s == 0] = 1; W = W / s
            elif use_bones:
                J[:, 0] = bone_nodes.index(ni); W[:, 0] = 1
            elif keep_local:
                pass   # vertices stay in the node's own space (bgodot's split mode: the scene places the node)
            else:
                M = world0[ni]
                P = (np.c_[P, np.ones(nv)] @ M.T)[:, :3]
                N = N @ np.linalg.inv(M[:3, :3]).T
                l = np.linalg.norm(N, axis=1, keepdims=True); l[l == 0] = 1; N = N / l
            mat = js['materials'][prim['material']] if 'material' in prim and prim['material'] < len(js.get('materials', [])) else {}
            pbr = mat.get('pbrMetallicRoughness', {})
            rgba = list(pbr.get('baseColorFactor', [1, 1, 1, 1]))
            tname = ''
            if 'baseColorTexture' in pbr:
                tex = js['textures'][pbr['baseColorTexture']['index']]
                ii = tex['source']
                if ii not in tex_names:
                    tn = '%s_t%d' % (name, ii)
                    tex_names[ii] = tn
                    tex_out[tn] = tex_entry(g.image(ii), tex_size)
                tname = tex_names[ii]
            elif keep_names and mat.get('name'):
                tname = '@' + mat['name'][:30]   # untextured part: the material's name (bgodot scripts look materials up by name)
            parts.append(dict(P=P, N=N, UV=UV, J=J, W=W, idx=idx, tex=tname, rgba=rgba))
    # simplify every part in proportion to its triangle count
    total = sum(len(p['idx']) // 3 for p in parts)
    for p in parts:
        t = len(p['idx']) // 3
        target = max(8, int(max_tris * t / max(total, 1)))
        p['P'], p['N'], p['UV'], p['J'], p['W'], p['idx'] = simplify(p['P'], p['N'], p['UV'], p['J'], p['W'], p['idx'], target)
    # assemble
    vbuf = b''; ibuf = []; pblob = b''; base = 0; tri_at = 0
    allp = []
    for p in parts:
        nv = len(p['P'])
        v = np.zeros(nv, dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('uv', '<f4', 2), ('j', 'u1', 4), ('w', 'u1', 4)])
        v['p'] = p['P']; v['n'] = p['N']; v['uv'] = p['UV']; v['j'] = p['J']
        v['w'] = np.clip(np.round(p['W'] * 255), 0, 255).astype(np.uint8)
        vbuf += v.tobytes()
        ibuf.append((p['idx'] + base).astype(np.uint32))
        nt = len(p['idx']) // 3
        pblob += struct.pack('<32sII4f', p['tex'].encode()[:31], tri_at, nt, *p['rgba'])
        tri_at += nt; base += nv
        allp.append(p['P'])
    idx = np.concatenate(ibuf) if ibuf else np.zeros(0, np.uint32)
    if base > 65535:
        raise SystemExit('%s: more than 65535 vertices after simplification' % name)
    idx16 = idx.astype('<u2').tobytes()
    if len(idx16) % 4:
        idx16 += b'\0\0'
    if allp:
        # bounding box in model space (rest pose)
        pts = np.concatenate(allp)
        bb = np.concatenate([pts.min(0), pts.max(0)]).astype(np.float32)
    else:
        bb = np.zeros(6, np.float32)
    # animation clips baked into bone matrices
    clips = []
    if use_bones and anims:
        for a in anims:
            cname = a.get('name', 'clip')
            if keep_clips is not None and cname not in keep_clips:
                continue
            chans = {}
            T = 0.0
            for ch in a['channels']:
                tgt = ch['target']
                if 'node' not in tgt:
                    continue
                s = a['samplers'][ch['sampler']]
                tin = g.accessor(s['input']).reshape(-1); vout = g.accessor(s['output'])
                interp = s.get('interpolation', 'LINEAR')
                if interp == 'CUBICSPLINE':
                    vout = vout[1::3]
                chans[(tgt['node'], tgt['path'])] = (tin, vout, interp)
                T = max(T, float(tin.max()))
            nf = max(2, int(math.ceil(T * fps)) + 1)
            frames = np.zeros((nf, len(bone_nodes), 12), dtype=np.float32)
            for f in range(nf):
                t = min(f / fps, T)
                local = []
                for i, n in enumerate(nodes):
                    tr = list(n.get('translation', [0, 0, 0])); ro = list(n.get('rotation', [0, 0, 0, 1])); sc = list(n.get('scale', [1, 1, 1]))
                    for path, cur in (('translation', tr), ('rotation', ro), ('scale', sc)):
                        c = chans.get((i, path))
                        if c is None:
                            continue
                        tin, vout, interp = c
                        k = int(np.searchsorted(tin, t, side='right')) - 1
                        if k < 0:
                            val = vout[0]
                        elif k >= len(tin) - 1:
                            val = vout[-1]
                        elif interp == 'STEP':
                            val = vout[k]
                        else:
                            u = (t - tin[k]) / max(tin[k + 1] - tin[k], 1e-9)
                            val = slerp(vout[k], vout[k + 1], u) if path == 'rotation' else vout[k] * (1 - u) + vout[k + 1] * u
                        cur[:] = [float(x) for x in val]
                    local.append(trs_to_mat(tr, ro, sc) if 'matrix' not in n or any((i, p) in chans for p in ('translation', 'rotation', 'scale')) else node_local(n))
                wm = world(local)
                for b, bn in enumerate(bone_nodes):
                    M = wm[bn] @ bone_ibm[b]
                    frames[f, b] = M[:3, :4].reshape(-1)
            clips.append((rename.get(cname, cname) if rename else cname, nf, float(fps), frames))
    elif use_bones:
        frames = np.zeros((1, len(bone_nodes), 12), dtype=np.float32)
        for b, bn in enumerate(bone_nodes):
            frames[0, b] = (world0[bn] @ bone_ibm[b])[:3, :4].reshape(-1)
        clips.append(('rest', 1, 1.0, frames))
    if clips and allp:
        # the bounding box of the first animation frame (rigid parts keep their vertices in node space)
        f0 = clips[0][3][0]
        pts = []
        for p in parts:
            Mb = f0[p['J'][:, 0].astype(int)] * 0
            acc = np.zeros((len(p['P']), 3))
            for k in range(4):
                w = p['W'][:, k:k + 1]
                if not (w > 0).any():
                    continue
                M = f0[p['J'][:, k].astype(int)].reshape(-1, 3, 4)
                acc += w * (np.einsum('nij,nj->ni', M[:, :, :3], p['P']) + M[:, :, 3])
            pts.append(acc)
        pts = np.concatenate(pts)
        bb = np.concatenate([pts.min(0), pts.max(0)]).astype(np.float32)
    out = b'BMSH' + struct.pack('<5I', base, tri_at, len(parts), len(bone_nodes), len(clips)) + bb.tobytes() + pblob + vbuf + idx16
    for cname, nf, cfps, frames in clips:
        out += struct.pack('<24sIfI', cname.encode()[:23], nf, cfps, 1)
    for cname, nf, cfps, frames in clips:
        out += frames.astype('<f4').tobytes()
    return out, tex_out


# ---------------------------------------------------------------- sounds
def _ulaw(pcm16):
    BIAS, CLIP = 0x84, 32635
    x = pcm16.astype(np.int32)
    sign = (x >> 8) & 0x80
    x = np.where(sign != 0, -x, x)
    x = np.minimum(x, CLIP) + BIAS
    exp = np.floor(np.log2(np.maximum(x, 1))).astype(np.int32) - 7
    exp = np.clip(exp, 0, 7)
    mant = (x >> (exp + 3)) & 0x0F
    return (~(sign | (exp << 4) | mant) & 0xFF).astype(np.uint8)


def sound_entry(path, rate=22050, gain=1.0, max_seconds=0):
    cmd = ['ffmpeg', '-v', 'error', '-i', path, '-ac', '1', '-ar', str(rate), '-f', 's16le', '-']
    if max_seconds:
        cmd[1:1] = ['-t', str(max_seconds)]
    raw = subprocess.run(cmd, capture_output=True, check=True).stdout
    pcm = np.frombuffer(raw, dtype='<i2').astype(np.float32) * gain
    pcm = np.clip(pcm, -32767, 32767).astype(np.int16)
    # trim trailing silence
    nz = np.nonzero(np.abs(pcm) > 40)[0]
    if len(nz):
        pcm = pcm[:min(len(pcm), int(nz[-1]) + rate // 20)]
    data = _ulaw(pcm).tobytes()
    return b'BSND' + struct.pack('<II', rate, len(pcm)) + data


# ---------------------------------------------------------------- the pack
def write_pack(path, entries):
    names = sorted(entries)
    head = 12 + 64 * len(names)
    off = (head + 15) & ~15
    table = b''; blobs = b''
    for n in names:
        data = entries[n]
        pad = (-(off + len(blobs))) % 16
        blobs += b'\0' * pad
        table += struct.pack('<56sII', n.encode()[:55], off + len(blobs), len(data))
        blobs += data
    with open(path, 'wb') as f:
        f.write(b'BPAK' + struct.pack('<II', 1, len(names)) + table)
        f.write(b'\0' * (off - head))
        f.write(blobs)
    return len(names)
