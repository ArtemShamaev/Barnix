#!/bin/sh
# Builds nocubecraft for the host (no window): sh tests/nocubecraft_host.sh OUT [extra gcc flags]
# Run: BJVM_SHOT=shot.ppm BJVM_THREADS=4 OUT auto [low|mid|high] [far|near] frames=300
set -e
cd "$(dirname "$0")/.."
out="$1"; shift
R="-Dbgx_open=gfx_open -Dbgx_present=gfx_present -Dbgx_close=gfx_close -Dbgx_display=gfx_display -Dbgx_poll=gfx_poll -Dbgx_key_held=gfx_key_held -Dbgx_keys_release=gfx_keys_release -Dbgx_mouse=gfx_mouse -Dbgx_millis=gfx_millis -Dbgx_cpus=gfx_cpus -Dbgx_parallel=gfx_parallel"
B=BDK
gcc -m32 -O2 -c $R -I$B/include -I$B/runtime -Iapps -Iinclude -Ikernel $B/runtime/gfx.c -o "$out.gfx.o"
gcc -m32 -O2 -c -Iinclude -Ikernel -I$B/runtime drivers/video/font.c -o "$out.font.o"
for f in gl gl_raster glu; do gcc -m32 -O2 -c -DBXGL_HOST -I$B/include -I$B/runtime $B/runtime/$f.c -o "$out.$f.o"; done
gcc -m32 -O2 -c -I$B/include apps/java/host_gfx.c -o "$out.host_gfx.o"
gcc -m32 -O2 -g -Wall -Wextra -Wno-unused-parameter -DBREACH_HOST -DBXGL_HOST -Iapps -Iinclude -Ikernel -I$B/include -I$B/runtime "$@" \
    apps/nocubecraft.c tests/breachline_host.c kernel/text.c "$out.gfx.o" "$out.font.o" "$out.host_gfx.o" "$out.gl.o" "$out.gl_raster.o" "$out.glu.o" -lm -lpthread -o "$out"
