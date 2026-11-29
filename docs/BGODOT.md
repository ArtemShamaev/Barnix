# bgodot: a Godot project as one Barnix executable (design)

Status (2026-11-29): the pipeline exists and runs BS Racing and Vexillum; see "Architecture as built" and "Status".

## Goal

`bgodot PROJECT OUTDIR` (and an "Export > Barnix" preset in the Godot editor that calls it) turns a Godot 4 project into one file that runs
on Barnix, like a Windows export gives an `.exe`. Barnix does not run Godot; the file contains a Barnix-native program.

## Architecture as built (2026-11-29)

The first design said "translate GDScript to C". What was built is simpler and keeps GDScript semantics exactly: the exported file is the
**libgd runtime** (a Barnix program: GDScript interpreter plus the engine classes on the BDK) with the **compiled game appended**.

```
bgodot PROJECT OUTDIR [NAME]
  tools/bgodot/gdparse.py   parser (typed and untyped GDScript 4)          86 scripts of 3 projects parse
  tools/bgodot/gdc.py       scripts -> s-expression trees (locals resolved to slots), .tscn -> scene trees
  tools/bgodot/bgodot.py    project.godot (autoloads, input map, size), asset baking, pack, appends it to the runtime
                            assets: glb -> BMSH (tools/bpaklib.py, material names kept), png/jpg -> BTEX, wav/ogg/mp3 -> BSND
  tools/bgodot/rt/*.c       libgd runtime -> build/bgodot-rt.elf (make bgodot-rt)
      gd_core.c    allocator, names, strings, arrays, dictionaries, variants, printf
      gd_interp.c  s-expression loader, classes, calls, signals, lambdas, match
      gd_builtin.c operators, Vector/Color/Basis/Transform3D/Rect2(i), String/Array/Dictionary/PackedByteArray methods, global functions
      gd_engine.c, gd_engine_b.inc, gd_tween.inc   class table, node tree, properties, signals, input, tweens, timers, singletons, frame loop
      gd_res.c     asset pack, meshes (primitives, SurfaceTool, ArrayMesh), scenes, JSON, ConfigFile, FileAccess, noise, Image, AStar2D, MultiMesh
      gd_ui.c      Control layout (anchors, Box/Grid/Margin/Center/Scroll/Flow containers), drawing, mouse and keyboard, UI scaling to the render size
      gd_render.c  OpenGL scene (camera, lights, fog, materials, texture projection, imitated shaders) and AudioStreamPlayer
      gd_main.c    memory, files, input polling, boot, main loop
```
The result is one file: `ELF + pack + trailer`. On Linux/Mac-less hosts it runs with `bwine` (`tools/bwine`), on Barnix by name.
`tools/bgodot/bgodot` is the command; `addons/barnix_export` (copy into a project) adds Project > Tools > Export to Barnix.

**Language:** classes, inheritance, inner classes, enums, signals, lambdas, `match`, static functions/vars, `@onready`, typed
float coercion, integer division, `Dictionary.key` access, `super`. **Not done:** `await`, property setters/getters (`set:`/`get:`),
`match` guards, `Rect2i` as a Variant type is minimal, `Quaternion`, `AABB`.

**Engine:** see the class table in `gd_engine.c`. Physics (`RigidBody3D`, `VehicleBody3D`, collision queries) is not provided: a game
does its own. Shaders cannot run: four known shaders (terrain, water, fog, battle ground of Vexillum) are imitated by name in `gd_render.c`;
any other `ShaderMaterial` is drawn with its colour parameter.

## Status of the three targets

| project | result |
|---|---|
| **BS Racing** (`~/BS_Rasing`, rewritten for this: own car physics, 3 cars, 3 tracks, AI, laps, garage, settings, HUD, results) | plays: menu, garage, settings, Quick Race with 5 AI drivers, Time Trial, Free Drive, finish and results; ~60 fps in `bwine` at 800x450 |
| **Vexillum: Sands of Egypt** | boots: main menu with the 3D scene, faction choice, campaign map with the textured hex terrain, city, fields, river, HUD; battles and the later campaign screens are untested |
| **BS: Cities** | boots to its main menu; the intro scene is broken and the game needs more engine API (see the error list below) |

## Targets (2026-11-29)

| project | scripts | lines | typed / untyped vars | engine classes used |
|---|---|---|---|---|
| Vexillum: Sands of Egypt | 29 | 10.8k | 1944 / 30 | 126 |
| BS: Cities | 57 | 22.3k | 4235 / 63 | 204 |
| BS: Racing (3D racing, planned, does not exist yet) | - | - | - | see below |

The two real projects share 107 of their 223 distinct classes (Vector/Color/Array/Dictionary, Node3D, MeshInstance3D, the Control family,
StandardMaterial3D, RandomNumberGenerator, SurfaceTool, MultiMesh, AudioStreamWAV, Input). BS: Cities adds `GPUParticles3D`, `ImmediateMesh`,
`RenderingServer`, `Image`/`ImageTexture`, `ConfigFile`, `AStar2D`, 42 `ShaderMaterial` uses and `await` (32); Vexillum adds `RichTextLabel`,
`JSON`, `Label3D`.

**Front end status:** `tools/bgodot/gdparse.py` parses all 86 scripts of both projects (tokenizer, typed and untyped declarations, classes, enums,
signals, `match`, lambdas with block bodies inside calls, ternaries, casts, annotations, `$Path`/`%Name`) and finds the same number of functions as a
text search. `python3 tools/bgodot/bgodot.py --check PROJECT` lists the engine classes, language features and most used methods, i.e. what
`libgd` must provide. Not done yet: semantic analysis (type inference for `:=`), C generation, the runtime, assets, the editor preset.

**BS: Racing (theory).** A third project is the test that the runtime is general and not fitted to two games. A racing game would need what neither
project has: a vehicle model (`VehicleBody3D` / `RigidBody3D` or, more realistic here, a hand-written arcade car in GDScript that only needs `Vector3` and
`Basis` maths), track meshes from `Path3D`/`SurfaceTool`/`ArrayMesh`, collision queries (`PhysicsRayQueryParameters3D` or a heightfield function
written in script), a chase `Camera3D`, engine sound by changing the pitch of a looping `AudioStreamPlayer`, and particles for smoke. Plan: `libgd`
gets no general physics engine; raycasts and body queries are limited to a simple world of boxes and a heightfield, and a project that needs more
fails `--check` with a clear message. A racing game written in typed GDScript with its own car physics and track geometry would then translate like the others.

## Running on Barnix (2026-11-29, later)

Exports are normal Barnix programs: `make` builds `apps/bin/bsracing` and `apps/bin/vexillum` (the projects are looked up in `$(GODOT_PROJECTS)`, default `~`),
both are in `COMMANDS`, so `make barnix.iso` / `run-cd` carry them. `vexillum` was "command not found" before because it only existed in `apps/bin`.
Findings that cost time:

- Barnix programs have a **64 KiB stack**: libgd switches to a 6 MiB stack taken from the granted memory (`on_stack` in `gd_main.c`).
- `debugfs write` into `/usr/bin` of an existing image makes the entry invisible to Barnix (a tiny file fails the same way): test with the image `make` builds, not by patching one.
- Barnix's ext2 driver has no sparse files; `bgodot` XOR-whitens the pack with a fixed 1 KiB key so no block is all zeros (`gd_res.c` undoes it).
- `bgodot.cfg` in a project: `split res://assets/vehicles/*` keeps the nodes of those `.glb` files apart (a car's body, wheels and spoiler) instead of merging them.
- QEMU test of an export: `GUEST_MEMORY=2048M tests/bgodot_qemu_test.py` needs a program already on the ISO (the guest boots `barnix.iso`).
