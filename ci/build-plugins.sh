#!/bin/bash
# Build every plugin listed in ci/pins.tsv against a miRack tree prepared by ci/prepare-rack.sh.
# usage: ci/build-plugins.sh <rack dir> <pins.tsv> <output dir>
# A plugin that fails is logged and skipped; the script carries on with the rest.
set -u
RACK=$(realpath "$1"); PINS=$(realpath "$2"); OUT=$(realpath -m "$3")
JOBS=${JOBS:-$(nproc)}
mkdir -p "$OUT/plugins" "$OUT/logs"
# Plugins are built inside the Rack tree (plugins/<slug>), as miRack does: some Makefiles hard-code ../../plugin.mk.
WORK="$RACK/plugins"
mkdir -p "$WORK"
REPORT="$OUT/build-report.txt"
: > "$REPORT"

# Source fixes applied to every plugin before building.
fix_sources() {
    # libsamplerate's old home (mega-nerd.com) is gone; the same 0.1.9 release tarball is on GitHub.
    grep -rlZ --include=Makefile --include='*.mk' 'mega-nerd.com/SRC/libsamplerate' . 2>/dev/null |
        xargs -0 -r sed -i 's#http://www.mega-nerd.com/SRC/libsamplerate-0.1.9.tar.gz#https://github.com/libsndfile/libsamplerate/releases/download/0.1.9/libsamplerate-0.1.9.tar.gz#'
    # x86 SIMD intrinsics -> sse2neon on ARM (installed into the SDK by prepare-plugin-sdk.sh).
    if [ "$(uname -m)" = aarch64 ] || [ -n "${MPC_ARM32:-}" ]; then
        grep -rlZE --include='*.cpp' --include='*.hpp' --include='*.h' --include='*.cc' \
            '#include *<([a-z]?mmintrin|x86intrin)\.h>' . 2>/dev/null |
            xargs -0 -r sed -i -E 's@#include *<([a-z]?mmintrin|x86intrin)\.h>@#include "sse2neon_mpc.h"@'
    fi
}

# Per-plugin fixes, from miRack's plugin-list.mk plus fixes found while test-compiling.
pre_hook() {
    case "$1" in
        Bidoo) f=src/dep/gist/src/mfcc/MFCC.h; [ -f "$f" ] && sed -i '1i #include <cstddef>' "$f" ;;
        trowaSoft) [ -f src/TSParamTextField.hpp ] && perl -pi -e 's/bool\* isDirty/DirtyWrapper* isDirty/' src/TSParamTextField.hpp ;;
    esac
    [ -f "$PINS_DIR/patches/$1.sh" ] && sh "$PINS_DIR/patches/$1.sh"
    return 0
}
post_hook() {
    case "$1" in
        CharredDesert|SynthKit) cp -r deps/rack-components/res/* res/ 2>/dev/null ;;
        DHE-Modules) cp -r gui/res . 2>/dev/null ;;
    esac
    return 0
}
PINS_DIR=$(dirname "$PINS")

# For pins marked "auto": newest commit on the default branch that is still a Rack 0.6 plugin
# (no plugin.json, Makefile defines SLUG).
find_06_commit() {
    for c in $(git -C "$1" rev-list --first-parent --max-count=1500 HEAD); do
        git -C "$1" cat-file -e "$c:plugin.json" 2>/dev/null && continue
        git -C "$1" show "$c:Makefile" 2>/dev/null | grep -qE '^[[:space:]]*SLUG[[:space:]]*:?=' && { echo "$c"; return 0; }
    done
    return 1
}

ok=0; bad=0
while IFS=$'\t' read -r slug url commit note; do
    case "$slug" in ''|'#'*) continue;; esac
    log="$OUT/logs/$slug.log"
    echo "=== $slug ($commit)"
    d="$WORK/$slug"
    {
        git clone -q --filter=blob:none --no-checkout "$url" "$d" &&
        { [ "$commit" != auto ] || commit=$(find_06_commit "$d"); } &&
        echo "using commit $commit" &&
        git -C "$d" checkout -q "$commit" &&
        git -C "$d" submodule update --init --recursive --depth 1 &&
        cd "$d" && rm -f plugin.so plugin.dylib plugin.dll && fix_sources && pre_hook "$slug" &&
        { make -j"$JOBS" RACK_DIR="$RACK" || make RACK_DIR="$RACK"; } &&
        post_hook "$slug" &&
        make dist RACK_DIR="$RACK"
    } > "$log" 2>&1
    cd "$OUT"
    if ls "$d"/dist/*/plugin.so >/dev/null 2>&1; then
        for p in "$d"/dist/*/; do cp -r "$p" "$OUT/plugins/"; done
        printf 'OK\t%s\t%s\n' "$slug" "$commit" >> "$REPORT"; ok=$((ok+1))
    else
        printf 'FAILED\t%s\t%s\t(see logs/%s.log)\n' "$slug" "$commit" "$slug" >> "$REPORT"; bad=$((bad+1))
        tail -20 "$log"
    fi
    rm -rf "$d"
done < "$PINS"

printf '\n%d built, %d failed\n' "$ok" "$bad" | tee -a "$REPORT"
