#!/bin/bash
# Loads built module packs into miRack's real engine on a PC, without a screen, and runs every module for 1 s of audio.
# Finds packs that don't load, crash or output rubbish. Drawing is stubbed: panels still need a look on the MPC.
# usage: run_headless.sh <SDK from ci/prepare-plugin-sdk.sh> <folder with plugin.so and res> [more folders]
# Needs g++ and libjansson. Two or more folders where the first has EvenVCO and the second ADSR also test pitch and envelope.
set -euo pipefail
here=$(dirname "$(realpath "$0")"); S=$(realpath "$1"); shift
packs=(); for p in "$@"; do packs+=("$(realpath "$p")"); done
W=$(mktemp -d); mkdir "$W/o"; J=$(ldconfig -p | awk '/libjansson\.so/{print $NF; exit}')
I="-I$S/include"; for d in include nanovg/src nanosvg/src oui-blendish osdialog pffft tinythread/source speexdsp/include; do I="$I -I$S/dep/$d"; done
F="-O2 -DSTEPS=4410 -w -fPIC -DARCH_LIN -DVERSION=0.6 -ffast-math -fno-finite-math-only $I"
export F W
ls "$S"/src/{app,ui,widgets,dsp}/*.cpp "$S"/src/util/{random,string,system,logger,color}.cpp "$S"/src/{engine,asset,tags,settings}.cpp "$here/headless_host.cpp" |
	xargs -P"$(nproc)" -I{} sh -c 'g++ -std=c++14 $F -c "{}" -o "$W/o/$(echo "{}" | tr / _).o"'
gcc $F -fno-semantic-interposition -c "$S/dep/pffft/pffft.c" -o "$W/o/pffft.o"
gcc $F -DFLOATING_POINT -DUSE_SMALLFT -DHAVE_STDINT_H '-DEXPORT=' -c "$S/dep/speexdsp/libspeexdsp/resample.c" -o "$W/o/resample.o"
# every function that is still missing (drawing, window) becomes one that does nothing
libs=("$J"); for l in c m stdc++ gcc_s pthread; do f=$(ldconfig -p | awk -v l="lib$l.so" 'index($1,l)==1{print $NF; exit}'); [ -z "$f" ] || libs+=("$f"); done
sos=(); for p in "${packs[@]}"; do sos+=("$p/plugin.so"); done
{ nm --defined-only "$W"/o/*.o; for f in "${libs[@]}" "${sos[@]}"; do nm -D --defined-only "$f"; done; } | awk 'NF>=3{print $3}' | sed 's/@.*//' | sort -u > "$W/have"
{ nm -u "$W"/o/*.o; for f in "${sos[@]}"; do nm -D -u "$f"; done; } | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u > "$W/need"
comm -23 "$W/need" "$W/have" | grep -vE '^(_GLOBAL_OFFSET_TABLE_|__dso_handle)$' > "$W/missing" || true
echo "missing in these packs, stubbed (should only be nvg... or window functions):"
for f in "${sos[@]}"; do nm -D -u "$f"; done | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u | comm -12 - "$W/missing" | c++filt
{ echo .text; while read -r s; do echo ".globl $s"; echo "$s:"; done < "$W/missing"; printf 'xor %%eax,%%eax\nret\n.section .note.GNU-stack,"",@progbits\n'; } > "$W/stubs.s"
gcc -c "$W/stubs.s" -o "$W/stubs.o"
g++ -rdynamic -o "$W/host" "$W"/o/*.o "$W/stubs.o" -Wl,--no-as-needed "$J" -ldl -lpthread
cd "$S"
for p in "${packs[@]}"; do VERBOSE=1 timeout 300 "$W/host" "$p" || echo "$p: FAILED, status $?"; done
[ "${#packs[@]}" -lt 2 ] || "$W/host" "${packs[@]}" | grep -E "EvenVCO|ADSR" || true
