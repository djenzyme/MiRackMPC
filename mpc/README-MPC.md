# miRack for MPC Live III

An unofficial port of [miRack](https://github.com/miRackModular/Rack) (Vitaly Pronkin's optimised
fork of VCV Rack 0.6 for Raspberry Pi) to the Akai MPC Live III, run through the MPC 3.11
Launchers enhancement. Not affiliated with Akai, VCV or the miRack developer.

## Install

1. Download the zip from the latest [release](../../releases) (or the `miRack-MPC-Launcher` artifact
   of the latest Actions run) and copy its `Launchers` folder to the root of the MPC's **SD card**
   (exFAT). You get `Launchers/miRack/`.
2. On the MPC: Preferences > Enhancements > **Enable Enhancements** (Launchers is ticked).
3. **Save your MPC project first**: the launcher closes the MPC software.
4. Open the mode menu, go to the page after the last page of modes, press **miRack**.

## Using it

| | |
| --- | --- |
| Press / turn a knob | Touch and drag with one finger |
| Scroll the rack | Drag with two fingers |
| Zoom | Pinch, or the Zoom slider |
| Right-click (module menus, delete) | Tap **Right click** on the toolbar, then tap the module |
| Back to the MPC | **Exit to MPC** on the toolbar (or File > Exit to MPC), **hold STOP for 1 s**, or **hold three fingers on the screen for 2 s** |
| Force-quit a hung miRack | Keep holding (STOP or fingers) for another 5 s |
| How busy the audio engine is | **DSP** on the toolbar (red above 85%) |

The MPC's pads, knobs and buttons appear as a MIDI device ("MPC LIVE III") in miRack's MIDI modules.
The Audio Out module connects to the MPC's main outputs 1/2 by itself, at 44.1 kHz.

## Files

On the SD card, inside `Launchers/miRack/`:

| Folder | What's in it |
| --- | --- |
| `user/patches/` | Patches. File > Save As fills in the next free name (`Patch 001`, `Patch 002`, ...): tap Save, or type your own on a USB keyboard; File > Open lists them, newest first |
| `user/presets/` | Module presets (module menu > Save/Load Preset) |
| `user/autosave.vcv` | The patch is saved here on exit and reloaded next time (no saving while you play, to spare the SD card: use Save As for anything you want to keep) |
| `plugins/` | Module packs, one folder each |
| `launch-log.txt`, `user/mirack-log.txt` | Logs, for troubleshooting: only written with `LOGS=1` in `run.sh` (off by default to spare the SD card) |

**Recordings** go to `miRack Recordings/` at the top of the SD card, where the MPC's browser can
load them. The Recorder module (Aaron-MicroTools) records 16-bit WAV by default; it saves when you
stop recording, so stop before exiting.

If miRack crashes within 15 seconds of starting, the next start begins with an empty rack and the
patch that crashed is kept as `user/autosave-crashed.vcv`.

## Settings

At the top of `Launchers/miRack/run.sh`:

| Setting | Default | |
| --- | --- | --- |
| `ROTATION` | 270 | Screen orientation (0, 90, 180, 270) |
| `SCALE` | 1.5 | Size of menus and toolbar |
| `EXIT_NOTE` | 0x51 | Button to hold for exit (the log lists the notes of buttons you press) |
| `FAST_CORES` | 1 | 1 = run only on the four fast cores of the Live III; 0 = all eight |
| `LOGS` | 0 | 1 = write the logs above (for troubleshooting); 0 = no logs, sparing the SD card |
| `EXIT_HOLD_MS` | 1000 | How long to hold it |

## How it works

- `src/mpc/glfw_sdl.c` replaces GLFW with SDL2 (KMSDRM video, evdev touch), draws into an offscreen
  buffer and turns it onto the portrait panel, and turns touch input to match.
- `src/mpc/osdialog_mpc.c` and `src/mpc/mpc.cpp` replace desktop file dialogs with touch menus and
  automatic file names.
- `src/mpc/mpc_audio.cpp` plays through one fixed ALSA device (`plughw:0,0`) instead of RtAudio, whose
  device probing hung the MPC.
- `mpc/mpc-exit-button.c` watches the STOP button (ALSA sequencer) and the touch screen to close miRack.
- Changing the version in `mpc/VERSION` (e.g. to `v1.1`) and committing builds everything and publishes
  a GitHub Release with that name (pushing a `v*` tag works too).
- Everything is built with `make MPC=1`; other builds are unchanged.
- The SD card is mounted noexec, so the launcher copies the program and each `plugin.so` to RAM
  (`/tmp/mirack`) and links the rest of each plugin folder back to the card.
- `ci/` and `.github/workflows/build-mpc.yml` build the app, its libraries and the module packs for
  64-bit ARM on GitHub Actions.

## Licences

miRack and VCV Rack source: BSD-3-Clause (`LICENSE.txt`). Component Library graphics in
`res/ComponentLibrary`: CC BY-NC 4.0 by Grayscale (non-commercial use only). Bundled libraries:
see `LICENSE-dist.txt`. Each module pack keeps its own licence file in its folder. The MPC changes
in this repository are under the same BSD-3-Clause licence.
