#!/usr/bin/env python3
"""bgodot: Godot 4 project -> Barnix executable (design: docs/BGODOT.md).

  bgodot.py --check PROJECT        list the engine classes and methods the project uses
  bgodot.py PROJECT OUTDIR [NAME]  compile the scripts, bake the assets and write OUTDIR/NAME: one Barnix executable
                                   (the libgd runtime with the game appended)
"""
import collections
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gdparse
from gdparse import N


def walk(n, visit):
    if isinstance(n, N):
        visit(n)
        for v in n.__dict__.values():
            walk(v, visit)
    elif isinstance(n, (list, tuple)):
        for v in n:
            walk(v, visit)


def project_files(root):
    out = []
    for f in glob.glob(os.path.join(root, "**", "*.gd"), recursive=True):
        if "/addons/" in f or "/.godot/" in f or "/legacy/" in f:
            continue
        out.append(f)
    return sorted(out)


def check(root):
    files = project_files(root)
    local = set()          # classes, enums, constants, autoloads and inner classes defined by the project
    asts = {}
    for f in files:
        ast = gdparse.parse(open(f, encoding="utf-8").read(), f)
        asts[f] = ast
        base = os.path.splitext(os.path.basename(f))[0]
        local.add(base)

        def defs(n):
            if n.kind in ("class_name", "class", "enum") and getattr(n, "name", None):
                local.add(n.name)
            elif n.kind == "var" and n.decl == "const":
                local.add(n.name)
        walk(ast, defs)
    proj = os.path.join(root, "project.godot")
    if os.path.exists(proj):
        for m in re.finditer(r'^(\w+)="\*?res://', open(proj, encoding="utf-8").read(), re.M):
            local.add(m.group(1))
    classes = collections.Counter()
    methods = collections.Counter()
    features = collections.Counter()

    def use(n):
        if n.kind == "name" and n.name[:1].isupper() and n.name not in local:
            classes[n.name] += 1
        elif n.kind == "type" and n.name[:1].isupper() and n.name.split(".")[0] not in local:
            classes[n.name.split(".")[0]] += 1
        elif n.kind == "extends" if hasattr(n, "kind") else False:
            classes[n.base.split(".")[0]] += 1
        elif n.kind == "call" and n.fn.kind == "attr":
            methods[n.fn.name] += 1
        elif n.kind == "lambda":
            features["lambda"] += 1
        elif n.kind == "await":
            features["await"] += 1
        elif n.kind == "match":
            features["match"] += 1
        elif n.kind == "signal":
            features["signal"] += 1
        elif n.kind == "getnode":
            features["$node path"] += 1
    for ast in asts.values():
        walk(ast, use)
    for ast in asts.values():
        for it in ast.items:
            if it.kind == "extends":
                classes[it.base.split(".")[0]] += 1
    return files, classes, methods, features, local


def project_info(root):
    info = {"name": os.path.basename(os.path.abspath(root)), "size": (1280, 720), "main": "", "autoloads": [], "actions": [], "clear": None}
    text = open(os.path.join(root, "project.godot"), encoding="utf-8").read()
    sec = ""
    for line in text.split("\n"):
        m = re.match(r"\[(.*)\]", line)
        if m:
            sec = m.group(1)
            continue
        if sec == "application":
            if line.startswith("config/name="):
                info["name"] = line.split("=", 1)[1].strip().strip('"')
            elif line.startswith("run/main_scene="):
                info["main"] = line.split("=", 1)[1].strip().strip('"')
        elif sec == "display":
            m = re.match(r"window/size/viewport_(width|height)=(\d+)", line)
            if m:
                w, h = info["size"]
                info["size"] = (int(m.group(2)), h) if m.group(1) == "width" else (w, int(m.group(2)))
        elif sec == "autoload":
            m = re.match(r'(\w+)="\*?(res://[^"]+)"', line)
            if m:
                info["autoloads"].append((m.group(1), m.group(2)))
        elif sec == "rendering":
            m = re.match(r"environment/defaults/default_clear_color=Color\(([^)]*)\)", line)
            if m:
                info["clear"] = [float(x) for x in m.group(1).split(",")[:3]]
        elif sec == "input":
            m = re.match(r"(\w+)=\{(.*)\}\s*$", line)
            if m:
                body = m.group(2)
                dead = re.search(r'"deadzone":([\d.]+)', body)
                keys = []
                for chunk in body.split("Object(")[1:]:
                    kind = re.match(r"(\w+)", chunk).group(1)
                    if kind == "InputEventKey":
                        k = re.search(r'"physical_keycode":(\d+)', chunk)
                        kc = re.search(r'"keycode":(\d+)', chunk)
                        v = int(k.group(1)) if k and int(k.group(1)) else (int(kc.group(1)) if kc else 0)
                        if v:
                            keys.append("k%d" % v)
                    elif kind == "InputEventMouseButton":
                        b = re.search(r'"button_index":(\d+)', chunk)
                        if b:
                            keys.append("m%s" % b.group(1))
                info["actions"].append((m.group(1), float(dead.group(1)) if dead else 0.5, keys))
    return info


def fnv(path):
    h = 2166136261
    for c in path.encode("utf-8"):
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h


def build(root, outdir, name=None, runtime=None, quiet=False, sidecar=None):
    import struct
    import gdc
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    import bpaklib
    info = project_info(root)
    entries = {}
    res_paths = set()
    scripts = []
    for f in project_files(root):
        rel = "res://" + os.path.relpath(f, root).replace(os.sep, "/")
        if rel.startswith("res://tests/"):
            continue
        src = open(f, encoding="utf-8").read()
        entries["g.%08x" % fnv(rel)] = gdc.compile_script(src, rel).encode("latin-1")
        scripts.append(rel)
        res_paths.update(re.findall(r'"(res://[^"]+)"', src))
    pending = [info["main"]] if info["main"] else []
    pending += sorted(p for p in res_paths if p.endswith(".tscn"))
    done = set()
    while pending:
        p = pending.pop()
        if p in done or not p.endswith(".tscn"):
            continue
        done.add(p)
        fp = os.path.join(root, p[6:])
        if not os.path.exists(fp):
            continue
        text = open(fp, encoding="utf-8").read()
        entries["c.%08x" % fnv(p)] = gdc.compile_scene(text, p).encode("latin-1")
        found = re.findall(r'path="(res://[^"]+)"', text)
        res_paths.update(found)
        pending += [x for x in found if x.endswith(".tscn")]
    stats = {"models": 0, "textures": 0, "sounds": 0, "missing": []}
    import glob as _glob
    import fnmatch
    split_patterns = []
    cfg = os.path.join(root, "bgodot.cfg")
    if os.path.exists(cfg):   # "split res://assets/vehicles/*": keep the glb's nodes apart (wheels, doors, ...)
        for line in open(cfg, encoding="utf-8"):
            if line.startswith("split "):
                split_patterns.append(line.split(None, 1)[1].strip())
    expanded = set()
    for p in list(res_paths):
        if "%" in p or p.endswith("/"):   # "res://assets/%s.glb" % name: every matching file
            pat = re.sub(r"%[sd]", "*", p) + ("*" if p.endswith("/") else "")
            for f in _glob.glob(os.path.join(root, pat[6:])):
                if os.path.isfile(f):
                    expanded.add("res://" + os.path.relpath(f, root).replace(os.sep, "/"))
            res_paths.discard(p)
    res_paths |= expanded
    for p in sorted(res_paths):
        fp = os.path.join(root, p[6:])
        ext = os.path.splitext(p)[1].lower()
        if not os.path.exists(fp):
            if ext in (".glb", ".gltf", ".png", ".jpg", ".wav", ".ogg", ".mp3"):
                stats["missing"].append(p)
            continue
        try:
            if ext in (".glb", ".gltf") and any(fnmatch.fnmatch(p, pat) for pat in split_patterns):
                import numpy as np
                g = bpaklib.Gltf(fp)
                nodes = g.js.get("nodes", [])
                parent = {c: i for i, n in enumerate(nodes) for c in n.get("children", [])}
                world = {}
                def wm(i):
                    if i not in world:
                        world[i] = (wm(parent[i]) if i in parent else np.eye(4)) @ bpaklib.node_local(nodes[i])
                    return world[i]
                lines = ['(node "root" "Node3D" (plus -1) (str ""))']
                for ni, n in enumerate(nodes):
                    if "mesh" not in n:
                        continue
                    nm = n.get("name", "node%d" % ni)
                    key = "%s#%s" % (p, nm)
                    bmsh, texs = bpaklib.build_model(fp, os.path.basename(p), max_tris=6000, tex_size=256, keep_names=True, node_filter=[ni], keep_local=True)
                    entries["m.%08x" % fnv(key)] = bmsh
                    for tn, tb in texs.items():
                        entries["t.%08x" % fnv(key + "#" + tn)] = tb
                    # the part's texture names are looked up under the glb path in the runtime: register them there too
                    for tn, tb in texs.items():
                        entries["t.%08x" % fnv(p + "#" + tn)] = tb
                    M = wm(ni)
                    cols = [M[:3, c] for c in range(3)]
                    tf = "(call \"Transform3D\" (call \"Basis\" %s) (call \"Vector3\" (float %r) (float %r) (float %r)))" % (
                        " ".join("(call \"Vector3\" (float %r) (float %r) (float %r))" % tuple(float(v) for v in c) for c in cols), float(M[0, 3]), float(M[1, 3]), float(M[2, 3]))
                    lines.append('(node %s "MeshInstance3D" (plus 0) (str "") (set "transform" %s) (set "mesh" (call "load" (str %s))))' % (gdc.q(nm), tf, gdc.q(key)))
                entries["c.%08x" % fnv(p)] = ("(scene\n%s)\n" % "\n".join(lines)).encode("latin-1")
                stats["models"] += 1
            elif ext in (".glb", ".gltf"):
                bmsh, texs = bpaklib.build_model(fp, os.path.basename(p), max_tris=1500, tex_size=256, keep_names=True)
                entries["m.%08x" % fnv(p)] = bmsh
                for tn, tb in texs.items():
                    entries["t.%08x" % fnv(p + "#" + tn)] = tb
                stats["models"] += 1
            elif ext in (".png", ".jpg", ".jpeg"):
                from PIL import Image
                entries["t.%08x" % fnv(p)] = bpaklib.tex_entry(Image.open(fp), 512)
                stats["textures"] += 1
            elif ext in (".wav", ".ogg", ".mp3"):
                entries["s.%08x" % fnv(p)] = bpaklib.sound_entry(fp, rate=22050)
                stats["sounds"] += 1
        except Exception as e:
            stats["missing"].append("%s (%s)" % (p, e))
    man = ["name %s" % info["name"], "size %d %d" % info["size"]]
    if info["main"]:
        man.append("main %s" % info["main"])
    if info["clear"]:
        man.append("clear %s" % " ".join("%g" % c for c in info["clear"]))
    man += ["script %s" % s for s in scripts]
    man += ["autoload %s %s" % a for a in info["autoloads"]]
    for nm, dead, keys in info["actions"]:
        man.append("action %s %g %s" % (nm, dead, " ".join(keys)))
    entries["manifest"] = ("\n".join(man) + "\n").encode("utf-8")
    os.makedirs(outdir, exist_ok=True)
    pack_path = os.path.join(outdir, ".pack.tmp")
    bpaklib.write_pack(pack_path, entries)
    pack = open(pack_path, "rb").read()
    os.remove(pack_path)
    runtime = runtime or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "build", "bgodot-rt.elf")
    elf = open(runtime, "rb").read()
    # The data is XOR-whitened with a fixed 1 KiB key: Barnix's ext2 driver rejects files with holes, and tools such as
    # debugfs turn zero blocks into holes. rt/gd_res.c undoes it.
    import numpy as np
    key = np.array([((i * 2654435761) ^ (i << 7) ^ 0xA5A5A5A5) & 0xFFFFFFFF for i in range(256)], dtype="<u4").view(np.uint8)
    arr = np.frombuffer(pack, dtype=np.uint8)
    pack = (arr ^ np.resize(key, len(arr))).tobytes()
    pad = (-len(elf)) % 16
    out = elf + b"\0" * pad
    off = len(out)
    if sidecar:   # the data in its own world-readable file (/usr/share/NAME/NAME.bpk); the program stays small
        os.makedirs(os.path.dirname(os.path.abspath(sidecar)), exist_ok=True)
        open(sidecar, "wb").write(pack)
        out = elf
    else:
        out += pack + struct.pack("<II", off, len(pack)) + b"BGODOTPK"
    exe = os.path.join(outdir, name or re.sub(r"[^a-z0-9]", "", info["name"].lower())[:20] or "game")
    open(exe, "wb").write(out)
    os.chmod(exe, 0o755)
    if not quiet:
        print("%s: %d scripts, %d models, %d textures, %d sounds, pack %d KiB, total %d KiB" % (exe, len(scripts), stats["models"], stats["textures"], stats["sounds"], len(pack) // 1024, len(out) // 1024))
        for m in stats["missing"]:
            print("  missing or failed:", m)
    return exe


def main(argv):
    if "--sidecar" in argv:
        i = argv.index("--sidecar")
        side = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    else:
        side = None
    if len(argv) >= 2 and argv[0] != "--check":
        build(argv[0], argv[1], argv[2] if len(argv) > 2 else None, sidecar=side)
        return 0
    if len(argv) == 2 and argv[0] == "--check":
        files, classes, methods, features, local = check(argv[1])
        print("%d scripts" % len(files))
        print("\nengine classes / types used (%d):" % len(classes))
        print("  " + ", ".join("%s %d" % kv for kv in classes.most_common()))
        print("\nlanguage features:", dict(features))
        print("\nmost used method names (%d distinct):" % len(methods))
        print("  " + ", ".join("%s %d" % kv for kv in methods.most_common(60)))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
