#!/bin/bash
# Makes this Debian (amd64) container build for 32-bit ARM, as first-generation MPCs need. GitHub's ARM runners can't run 32-bit code.
# The usual names (gcc, g++, strip, uname -m...) become the ARM versions, so the Makefiles of miRack and the module packs work unchanged.
# usage, in a workflow step: bash ci/cross-arm32.sh [extra armhf packages]
set -euo pipefail
dpkg --add-architecture armhf
apt-get update -q
apt-get install -y -q --no-install-recommends crossbuild-essential-armhf "$@"
B=/opt/arm32/bin; mkdir -p $B
for t in gcc g++ cpp ar as ld nm objcopy objdump ranlib strip readelf; do ln -sf /usr/bin/arm-linux-gnueabihf-$t $B/$t; done
ln -sf $B/gcc $B/cc; ln -sf $B/g++ $B/c++
printf '#!/bin/sh\n[ "$*" = -m ] && echo armv7l || exec /usr/bin/uname "$@"\n' > $B/uname; chmod 755 $B/uname
echo $B >> "$GITHUB_PATH"
F="-mcpu=cortex-a17 -mfpu=neon-vfpv4 -mfloat-abi=hard"
{
	echo MPC_ARM32=1
	echo PKG_CONFIG_LIBDIR=/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig
	echo "ASMFLAGS=$F"
} >> "$GITHUB_ENV"
$B/gcc -dumpmachine; $B/uname -m
