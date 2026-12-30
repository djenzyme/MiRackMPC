#!/bin/bash
# Build miRack for the MPC (64-bit ARM; 32-bit after ci/cross-arm32.sh) and package it as a launcher folder.
# Run from the repository root inside debian:bookworm on 64-bit ARM (see .github/workflows).
# usage: ci/build-app.sh <output dir>
#   -> <output dir>/Launchers/miRack/{launcher.json, button.png, run.sh, app/...}
# LOCAL_TEST=1 builds on any machine without ALSA/DRM (dummy audio/MIDI, no final link check).
set -euo pipefail
OUT=$(realpath -m "${1:-out}")
ROOT=$(pwd)
DEP="$ROOT/dep"               # Rack's own dependency prefix (dep/include, dep/lib)
SRC=$(mktemp -d)
JOBS=${JOBS:-$(nproc)}
export PKG_CONFIG_PATH="$DEP/lib/pkgconfig"
mkdir -p "$DEP/include" "$DEP/lib"

SDL_TAG=release-2.30.10
JANSSON_URL=https://github.com/akheron/jansson/releases/download/v2.14/jansson-2.14.tar.gz
LIBZIP_URL=https://github.com/nih-at/libzip/releases/download/v1.10.1/libzip-1.10.1.tar.gz
CURL_URL=https://github.com/curl/curl/releases/download/curl-8_11_1/curl-8.11.1.tar.gz
RTMIDI_TAG=v3.0.0     # the RtMidi API version Rack 0.6 was written for

# 32-bit build for first-generation MPCs: tools and environment come from ci/cross-arm32.sh
# The two builds share one launcher folder: programs in app/bin and app/lib, or app/bin32 and app/lib32.
CONFIGURE_HOST=; BITS=
[ -n "${MPC_ARM32:-}" ] && { CONFIGURE_HOST="--build=x86_64-linux-gnu --host=arm-linux-gnueabihf"; BITS=32; }

fetch() { curl -sSfL "$1" | tar xz -C "$SRC"; }
step() { echo; echo "=== $*"; }

git config --global url."https://github.com/miRackModular/".insteadOf "https://github.com/mi-rack/"
step "submodules"
git submodule update --init --depth 1 dep/nanovg dep/nanosvg dep/osdialog dep/oui-blendish \
	dep/tinythread dep/speexdsp dep/math-neon dep/optimized-routines dep/rtaudio dep/glfw

if [ -n "${SDL_PREFIX:-}" ]; then
	export PKG_CONFIG_PATH="$SDL_PREFIX/lib/pkgconfig:$PKG_CONFIG_PATH"
else
	step "SDL2 ($SDL_TAG): KMSDRM + ALSA, using the MPC's own GPU/sound libraries at run time"
	git clone -q --depth 1 --branch "$SDL_TAG" https://github.com/libsdl-org/SDL "$SRC/SDL"
	SDL_OPTS="-DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_VULKAN=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=ON
		-DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_DBUS=OFF -DSDL_IBUS=OFF
		-DSDL_STATIC=OFF -DSDL_TEST=OFF"
	if [ -z "${LOCAL_TEST:-}" ]; then
		SDL_OPTS="$SDL_OPTS -DSDL_KMSDRM=ON -DSDL_KMSDRM_SHARED=ON -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON -DSDL_LIBUDEV=ON"
	else
		SDL_OPTS="$SDL_OPTS -DSDL_KMSDRM=OFF"
	fi
	cmake -S "$SRC/SDL" -B "$SRC/SDL/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEP" $SDL_OPTS > "$SRC/sdl-cmake.log"
	grep -E "SDL_KMSDRM|SDL_ALSA|OPENGLES" "$SRC/sdl-cmake.log" || true
	cmake --build "$SRC/SDL/build" -j "$JOBS" > /dev/null
	cmake --install "$SRC/SDL/build" > /dev/null
fi

step "jansson"
fetch "$JANSSON_URL"
cmake -S "$SRC"/jansson-2.14 -B "$SRC/jansson-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEP" \
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON -DJANSSON_BUILD_SHARED_LIBS=OFF -DJANSSON_BUILD_DOCS=OFF \
	-DJANSSON_EXAMPLES=OFF -DJANSSON_WITHOUT_TESTS=ON > /dev/null
cmake --build "$SRC/jansson-build" -j "$JOBS" > /dev/null && cmake --install "$SRC/jansson-build" > /dev/null

step "speexdsp"
( cd dep/speexdsp && ./autogen.sh > /dev/null 2>&1 &&
  ./configure $CONFIGURE_HOST --prefix="$DEP" --disable-shared --enable-static --with-pic --disable-examples > /dev/null &&
  make -j "$JOBS" > /dev/null && make install > /dev/null )

step "RtAudio / RtMidi (ALSA)"
AUDIO_DEF=-D__LINUX_ALSA__; MIDI_DEF=-D__LINUX_ALSA__
[ -n "${LOCAL_TEST:-}" ] && { AUDIO_DEF=-D__RTAUDIO_DUMMY__; MIDI_DEF=-D__RTMIDI_DUMMY__; }
git clone -q --depth 1 --branch "$RTMIDI_TAG" https://github.com/thestk/rtmidi "$SRC/rtmidi"
g++ -O2 -fPIC $AUDIO_DEF -c dep/rtaudio/RtAudio.cpp -o "$SRC/RtAudio.o"
g++ -O2 -fPIC $MIDI_DEF -c "$SRC/rtmidi/RtMidi.cpp" -o "$SRC/RtMidi.o"
ar rcs "$DEP/lib/librtaudio.a" "$SRC/RtAudio.o"
ar rcs "$DEP/lib/librtmidi.a" "$SRC/RtMidi.o"
cp dep/rtaudio/RtAudio.h "$DEP/include/"
mkdir -p "$DEP/include/rtmidi" && cp "$SRC/rtmidi/RtMidi.h" "$DEP/include/rtmidi/"

step "libzip (no encryption or extra compressors)"
fetch "$LIBZIP_URL"
cmake -S "$SRC"/libzip-1.10.1 -B "$SRC/libzip-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEP" \
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF \
	-DBUILD_OSSFUZZ=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF -DENABLE_GNUTLS=OFF -DENABLE_OPENSSL=OFF \
	-DENABLE_MBEDTLS=OFF -DENABLE_COMMONCRYPTO=OFF -DENABLE_WINDOWS_CRYPTO=OFF -DENABLE_BZIP2=OFF \
	-DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF > /dev/null
cmake --build "$SRC/libzip-build" -j "$JOBS" > /dev/null && cmake --install "$SRC/libzip-build" > /dev/null

step "curl (static, OpenSSL, HTTP(S) only)"
fetch "$CURL_URL"
( cd "$SRC"/curl-8.11.1 && ./configure $CONFIGURE_HOST --prefix="$DEP" --disable-shared --enable-static --with-pic \
	--with-openssl --without-libpsl --without-brotli --without-zstd --without-nghttp2 --without-libidn2 \
	--without-librtmp --without-libssh2 --without-zlib --disable-ldap --disable-ldaps --disable-rtsp \
	--disable-dict --disable-telnet --disable-tftp --disable-pop3 --disable-imap --disable-smtp \
	--disable-gopher --disable-mqtt --disable-smb --disable-manual --disable-docs --disable-symbol-hiding \
	--with-ca-bundle=/etc/ssl/certs/ca-certificates.crt --with-ca-path=/etc/ssl/certs > /dev/null &&
  make -j "$JOBS" > /dev/null && make install > /dev/null )

step "ARM optimised maths (optimized-routines)"
cmake -S dep/optimized-routines -B "$SRC/or-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON > /dev/null
cmake --build "$SRC/or-build" -j "$JOBS" > /dev/null
find "$SRC/or-build" -name 'libmathlib_static.a' -exec cp {} "$DEP/lib/" \;
cp dep/optimized-routines/math/include/arm_math.h "$DEP/include/"
ls -la "$DEP/lib/libmathlib_static.a"

step "headers"
mkdir -p "$DEP/include/GLFW" && cp dep/glfw/include/GLFW/*.h "$DEP/include/GLFW/"
if [ ! -f dep/pffft/pffft.h ]; then
	git clone -q https://github.com/marton78/pffft "$SRC/pffft"
	git -C "$SRC/pffft" checkout -q "$(git -C "$SRC/pffft" rev-list --max-parents=0 HEAD | tail -1)"
	mkdir -p dep/pffft && cp "$SRC/pffft/pffft.h" "$SRC/pffft/pffft.c" dep/pffft/
fi

# 32-bit ARM: pffft's hand-written convolution insists on 16-byte aligned memory, but new and malloc only give 8 there
# (crash in Befaco's Spring Reverb). Without the ":128" hints any float array works, at the same speed.
sed -i 's/,:128\]/]/' dep/pffft/pffft.c

step "miRack (make MPC=1)"
MAKE_EXTRA=()
[ -n "${LOCAL_TEST:-}" ] && MAKE_EXTRA=(LDFLAGS="-Wl,--unresolved-symbols=ignore-all")
make -j "$JOBS" MPC=1 VERSION=0.6.13-mpc "${MAKE_EXTRA[@]}"

step "exit button helper"
if [ -z "${LOCAL_TEST:-}" ]; then
	gcc -O2 -Wall -o "$SRC/mpc-exit-button" mpc/mpc-exit-button.c -lasound
fi

step "package"
L="$OUT/Launchers/miRack"
rm -rf "$L"; mkdir -p "$L/app/bin$BITS" "$L/app/lib$BITS" "$L/plugins"
cp mpc/launcher/launcher.json mpc/launcher/button.png mpc/launcher/run.sh "$L/"
strip -o "$L/app/bin$BITS/Rack" Rack
[ -f "$SRC/mpc-exit-button" ] && cp "$SRC/mpc-exit-button" "$L/app/bin$BITS/"
cp -L "${SDL_PREFIX:-$DEP}"/lib/libSDL2-2.0.so.0 "$L/app/lib$BITS/"
cp -r res template.vcv LICENSE* "$L/app/"
cp mpc/README-MPC.md "$L/README.txt" 2>/dev/null || true

step "dependency check"
for f in "$L/app/bin$BITS/"* "$L/app/lib$BITS/"*; do
	echo "-- $(basename "$f")"
	readelf -d "$f" | grep NEEDED | sed 's/.*\[\(.*\)\]/   needs \1/'
	echo "   newest glibc symbol: $(objdump -T "$f" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
	# Libraries the MPC provides (glibc 2.39, GLIBCXX 3.4.32, Mesa GLES, ALSA) or that we ship.
	for lib in $(readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
		case "$lib" in
			libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|librt.so.*|ld-linux*|libstdc++.so.*|libgcc_s.so.*|libasound.so.*|libGLESv2.so.*|libSDL2-2.0.so.*) ;;
			*) echo "   WARNING: $lib is not on the MPC and not bundled";;
		esac
	done
done
step "symbols plugins need from miRack"
missing=0
nm -D --defined-only Rack > "$SRC/rack-symbols.txt"
for s in ARM__powf json_object_key_to_iter json_loadf speex_resampler_set_input_stride curl_easy_perform \
	_ZN4rack11LightWidget4drawEP10NVGcontext; do
	if [ -n "${LOCAL_TEST:-}" ] && [ "$s" = ARM__powf ]; then continue; fi
	grep -qw "$s" "$SRC/rack-symbols.txt" && echo "   ok $s" || { echo "   MISSING $s"; missing=1; }
done
[ $missing = 0 ] || { echo "miRack does not export symbols plugins need" >&2; exit 1; }
rm -rf "$SRC"
echo "Launcher folder: $L"
