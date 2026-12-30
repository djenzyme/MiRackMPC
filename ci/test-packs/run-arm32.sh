#!/bin/bash
# Loads every built 32-bit module pack into miRack's real engine, in an emulator (qemu) and without a screen, and runs each module briefly.
# Finds packs that don't load or crash on 32-bit ARM. Drawing is stubbed, and speed says nothing about the MPC.
# usage: run-arm32.sh <SDK from ci/prepare-plugin-sdk.sh> <folder with the packs> <report>      (after ci/cross-arm32.sh)
set -euo pipefail
here=$(dirname "$(realpath "$0")"); S=$(realpath "$1"); P=$(realpath "$2"); R=$(realpath -m "$3")
L=/usr/lib/arm-linux-gnueabihf; J=$(ls /usr/lib/arm-linux-gnueabihf/libjansson.so.4)
W=$(mktemp -d); mkdir "$W/o"
I="-I$S/include"; for d in include nanovg/src nanosvg/src oui-blendish osdialog pffft tinythread/source speexdsp/include math-neon/src; do I="$I -I$S/dep/$d"; done
F="-O2 -w -fPIC -mcpu=cortex-a17 -mfpu=neon-vfpv4 -mfloat-abi=hard -DARCH_LIN -DVERSION=0.6 -DSTEPS=4410 -ffast-math -fno-finite-math-only $I"
export F W
ls "$S"/src/{app,ui,widgets,dsp}/*.cpp "$S"/src/util/{random,string,system,logger,color}.cpp "$S"/src/{engine,asset,tags,settings}.cpp "$here/headless_host.cpp" |
	xargs -P"$(nproc)" -I{} sh -c 'g++ -std=c++14 $F -c "{}" -o "$W/o/$(echo "{}" | tr / _).o"'
gcc $F -fno-semantic-interposition -c "$S/dep/pffft/pffft.c" -o "$W/o/pffft.o"
gcc $F -DFLOATING_POINT -DUSE_SMALLFT -DHAVE_STDINT_H '-DEXPORT=' -c "$S/dep/speexdsp/libspeexdsp/resample.c" -o "$W/o/resample.o"
# every function that is still missing (drawing, window) becomes one that does nothing
libs=("$J"); for l in libc.so.6 libm.so.6 libstdc++.so.6 libgcc_s.so.1 ld-linux-armhf.so.3; do libs+=("$L/$l"); done
sos=("$P"/*/plugin.so)
{ nm --defined-only "$W"/o/*.o; for f in "${libs[@]}" "${sos[@]}"; do nm -D --defined-only "$f"; done; } | awk 'NF>=3{print $3}' | sed 's/@.*//' | sort -u > "$W/have"
{ nm -u "$W"/o/*.o; for f in "${sos[@]}"; do nm -D -u "$f"; done; } | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u > "$W/need"
comm -23 "$W/need" "$W/have" | grep -vE '^(_GLOBAL_OFFSET_TABLE_|__dso_handle|__aeabi_.*)$' > "$W/missing" || true
{ printf '.text\n.arm\n'; while read -r s; do [ "$s" = ARM__powf ] || printf '.globl %s\n.type %s,%%function\n%s:\n' "$s" "$s" "$s"; done < "$W/missing"; printf 'mov r0,#0\nbx lr\n.section .note.GNU-stack,"",%%progbits\n'; } > "$W/stubs.s"
gcc -c "$W/stubs.s" -o "$W/stubs.o"
# miRack uses ARM's own powf; here the ordinary one does
printf '#include <math.h>\nfloat ARM__powf(float a, float b) { return powf(a, b); }\n' > "$W/powf.c"; gcc $F -c "$W/powf.c" -o "$W/powf.o"
g++ -rdynamic -o "$W/host" "$W"/o/*.o "$W/stubs.o" "$W/powf.o" -Wl,--no-as-needed "$J" -ldl -lpthread
cd "$S"
# the loader and libraries are the ones of the armhf packages, all from one glibc (not the cross compiler's own copy)
export W P
ls "$P" | xargs -P"$(nproc)" -I{} sh -c 'VERBOSE=1 timeout -k 5 600 qemu-arm-static "$W/host" "$P/{}" > "$W/{}.txt" 2>&1; s=$?; [ $s = 0 ] || echo "FAILED {}: status $s" >> "$W/{}.txt"'
cat "$W"/*.txt | grep -v 'missing svg' > "$R" || true
grep -E 'FAILED|BAD|CRASH|HANGS| at |bad$' "$R" || true
echo; echo "$(grep -c 'modules ran' "$R") pack(s) ran, $(grep -c '^FAILED' "$R" || true) failed"
