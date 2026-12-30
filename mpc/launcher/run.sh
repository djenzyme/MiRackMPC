#!/bin/sh
# miRack launcher for standalone MPCs of both generations (MPC 3.11+, Launchers enhancement on).
# Stops the MPC software, runs miRack full screen, and restarts the MPC software when miRack closes
# (Exit to MPC button, hold STOP for 1 s, or hold three fingers on the screen for 2 s;
# keep holding 5 s longer to force-quit a hung miRack).
#
# Card layout (this folder = Launchers/miRack/ on the SD card):
#   app/      miRack program, libraries and resources (bin32 and lib32: first-generation MPCs)
#   plugins/  module packs, one folder each (plugin.so: Live III and other Gen 2; plugin-arm32.so: Gen 1)
#   user/     settings, autosave, patches/, presets/  (created on first run)
# Recordings: "miRack Recordings" at the top of the same card (load them in the MPC browser).

# ---- settings -----------------------------------------------------------------------------------
ROTATION=270        # the panel is portrait; 270 shows landscape the right way up
SCALE=1.5           # size of menus and toolbar (1 = smallest); module zoom is set inside miRack
EXIT_NOTE=0x51      # STOP button
EXIT_HOLD_MS=1000
FAST_CORES=1        # 1 = on the Live III, run only on the four fast cores (4-7); 0 = on all eight
LOGS=0              # 1 = write launch-log.txt and user/mirack-log.txt (troubleshooting); 0 = no logs,
                    # to spare the SD card
# -------------------------------------------------------------------------------------------------

D="${AZ0X_SCRIPT_SRCDIR:-$(cd "$(dirname "$0")" && pwd)}"
# Recordings go to a folder at the top of the card this launcher is on (…/Launchers/miRack -> card),
# where the MPC's browser finds them easily.
RECORDINGS="$(dirname "$(dirname "$D")")/miRack Recordings"
T=/tmp/mirack
if [ "$LOGS" = 1 ]; then
	LOG="$D/launch-log.txt"; APPLOG="$D/user/mirack-log.txt"
	: > "$LOG"
else
	LOG=/dev/null; APPLOG=/dev/null
fi
exec >> "$LOG" 2>&1   # append mode: the exit helper writes to the same log
echo "miRack launch $(date)"

# one instance only
if ! mkdir /tmp/mirack.lock 2>/dev/null; then
	echo "already running"; exit 0
fi

restart_mpc() {
	rm -rf /tmp/mirack.lock
	echo "restarting MPC software"
	systemctl start acvs
}
trap restart_mpc EXIT

# 32-bit (Gen 1: MPC One, Live, X, Key...) or 64-bit (Gen 2: Live III, XL...) programs
case "$(uname -m)" in
	aarch64) BITS=; SO=plugin.so ;;
	*) BITS=32; SO=plugin-arm32.so ;;
esac

# The SD card and USB drives are mounted noexec, so programs and plugin binaries run from RAM.
sync
systemctl stop acvs
rm -rf "$T"
mkdir -p "$T/bin" "$T/lib" "$T/plugins" "$D/user"
cp "$D/app/bin$BITS/"* "$T/bin/" && cp "$D/app/lib$BITS/"* "$T/lib/" || { echo "copy failed"; exit 1; }
chmod 755 "$T/bin/"*

# Plugins: copy each plugin.so (or plugin-arm32.so, under that name) to RAM, link everything else (res/, samples) back to the card.
n=0
for p in "$D"/plugins/*/; do
	[ -f "$p/$SO" ] || continue
	s=$(basename "$p")
	mkdir -p "$T/plugins/$s"
	for f in "$p"*; do
		b=$(basename "$f")
		case "$b" in
			"$SO") cp "$f" "$T/plugins/$s/plugin.so" ;;
			plugin.so|plugin-arm32.so) ;;
			*) ln -s "$f" "$T/plugins/$s/$b" ;;
		esac
	done
	n=$((n+1))
done
echo "$n plugin(s) staged"

export LD_LIBRARY_PATH="$T/lib"
export HOME="$D/user"
export MIRACK_GLOBAL="$D/app"
export MIRACK_USER="$D/user"
export MIRACK_PLUGINS="$T/plugins"
export MIRACK_RECORDINGS="$RECORDINGS"
export MIRACK_ROTATION="$ROTATION"
export MIRACK_SCALE="$SCALE"
export SDL_VIDEODRIVER=kmsdrm
# the first sound card with an output: 0 on the MPC Live III, 1 on the MPC One (its MIDI is card 0)
SND=$(awk -F'[-:]' '/playback/ { print $1 + 0 "," $2 + 0; exit }' /proc/asound/pcm 2>/dev/null)
export MIRACK_AUDIO_DEVICE="plughw:${SND:-0,0}"
echo "$(uname -n) $(uname -m), sound $MIRACK_AUDIO_DEVICE"
# first-generation MPCs: take the start picture off the display
[ -n "$BITS" ] && sleep 1 && command -v az0x-splashctl > /dev/null && az0x-splashctl drop-display

PIN=
if [ "$FAST_CORES" = 1 ] && [ "$(cat /sys/devices/system/cpu/cpu4/cpu_capacity 2>/dev/null)" = 1024 ] \
	&& taskset -c 4-7 true 2>/dev/null; then
	PIN="taskset -c 4-7"
fi
echo "cores: ${PIN:-all}"
$PIN "$T/bin/Rack" > "$APPLOG" 2>&1 &
PID=$!
echo "miRack pid $PID"
"$T/bin/mpc-exit-button" "$PID" "$EXIT_NOTE" "$EXIT_HOLD_MS" "$LOG" &
wait "$PID"
echo "miRack exited with status $?"
sync
