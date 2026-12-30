#!/bin/sh
# Prepare a miRack (Rack 0.6 fork) tree that plugins can be compiled against.
# Only headers and build rules are needed for plugins: the Rack app itself is not built here.
# usage: ci/prepare-plugin-sdk.sh <dest dir> [miRack source repo]
#   With a source repo (normally ".", this repository), that tree is used; otherwise upstream
#   miRackModular/Rack at RACK_COMMIT.
set -eu
CI_DIR=$(cd "$(dirname "$0")" && pwd)
DEST=${1:-rack}
SRC_REPO=${2:-}
RACK_COMMIT=c4774022f2e2769ba685b1f46af1bd605a0d7c26   # miRackModular/Rack master, 13 Jun 2019

# The old "mi-rack" GitHub organisation was renamed to "miRackModular".
git config --global url."https://github.com/miRackModular/".insteadOf "https://github.com/mi-rack/"

if [ -n "$SRC_REPO" ]; then
    git clone -q "$SRC_REPO" "$DEST"
    cd "$DEST"
else
    git clone -q https://github.com/miRackModular/Rack "$DEST"
    cd "$DEST"
    git checkout -q "$RACK_COMMIT"
fi
git submodule update --init --depth 1 \
    dep/nanovg dep/nanosvg dep/osdialog dep/oui-blendish dep/tinythread \
    dep/speexdsp dep/math-neon dep/optimized-routines dep/rtaudio dep/glfw

T=$(mktemp -d)
git clone -q --depth 1 --branch v2.10 https://github.com/akheron/jansson "$T/jansson"
git clone -q --depth 1 --branch v3.0.0 https://github.com/thestk/rtmidi "$T/rtmidi"
git clone -q https://github.com/marton78/pffft "$T/pffft"
# Rack links curl 7.59 statically and exports it (-rdynamic); plugins such as Bidoo only need its headers.
git clone -q --depth 1 --branch curl-7_59_0 https://github.com/curl/curl "$T/curl"
# pffft's original bitbucket home is gone; marton78/pffft starts from Julien Pommier's original files.
git -C "$T/pffft" checkout -q "$(git -C "$T/pffft" rev-list --max-parents=0 HEAD | tail -1)"

mkdir -p dep/include/speex dep/include/rtmidi dep/include/GLFW dep/pffft
cp "$T/jansson/src/jansson.h" dep/include/
sed -e 's/@json_inline@/inline/' -e 's/@json_have_long_long@/1/' -e 's/@json_have_localeconv@/1/' \
    -e 's/@json_have_atomic_builtins@/1/' -e 's/@json_have_sync_builtins@/1/' \
    "$T/jansson/src/jansson_config.h.in" > dep/include/jansson_config.h
cp dep/speexdsp/include/speex/*.h dep/include/speex/
sed -e 's/@SIZE16@/int16_t/;s/@USIZE16@/uint16_t/;s/@SIZE32@/int32_t/;s/@USIZE32@/uint32_t/' \
    -e 's/@INCLUDE_STDINT@/#include <stdint.h>/' \
    dep/speexdsp/include/speex/speexdsp_config_types.h.in > dep/include/speex/speexdsp_config_types.h
cp dep/rtaudio/RtAudio.h dep/include/
cp "$T/rtmidi/RtMidi.h" dep/include/rtmidi/
cp dep/glfw/include/GLFW/*.h dep/include/GLFW/
cp "$T/pffft/pffft.h" "$T/pffft/pffft.c" dep/pffft/
cp dep/optimized-routines/math/include/arm_math.h dep/include/
# 32-bit ARM: pffft's hand-written convolution insists on 16-byte aligned memory, but new and malloc only give 8 there
# (crash in Befaco's Spring Reverb). Without the ":128" hints any float array works, at the same speed.
sed -i 's/,:128\]/]/' dep/pffft/pffft.c
# x86 SIMD -> NEON for plugins: maintained sse2neon (MIT) plus a few extra MMX helpers.
git clone -q https://github.com/DLTcollab/sse2neon "$T/sse2neon"
git -C "$T/sse2neon" checkout -q 2272251cc3ad9cba8b8c47c4065811cfb396b802
cp "$T/sse2neon/sse2neon.h" dep/include/
cp "$CI_DIR/sse2neon_mpc.h" dep/include/
cp -r "$T/curl/include/curl" dep/include/
rm -rf "$T"

# 64-bit ARM support (arch-mpc.mk); already part of this repository's tree.
if ! grep -q arch-mpc.mk arch.mk; then
cat > arch-mpc.mk <<'EOF2'
ifneq (,$(findstring aarch64,$(CPU)))
	CPU := arm64-aarch64
	ARM_CPU_FLAGS := -march=armv8.2-a -mtune=cortex-a76
endif
EOF2
awk '{print} /CPU = \$\(shell uname -m\)/ {print "\tinclude $(RACK_DIR)/arch-mpc.mk"}' arch.mk > arch.mk.new
mv arch.mk.new arch.mk
fi
grep -q arch-mpc.mk arch.mk || { echo "patching arch.mk failed" >&2; exit 1; }

printf '#include "rack.hpp"\nint main(){return 0;}\n' > /tmp/rack-hdr-test.cpp
${CXX:-g++} -std=c++11 -fsyntax-only -Iinclude -Idep/include -Idep/nanovg/src -Idep/nanosvg/src \
    -Idep/oui-blendish -Idep/osdialog -Idep/pffft -Idep/tinythread/source -Idep/math-neon/src \
    /tmp/rack-hdr-test.cpp
echo "miRack headers ready in $(pwd)"
