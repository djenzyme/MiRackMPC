**miRack** (an optimised fork of VCV Rack 0.6) running on **standalone Akai MPCs** through the MPC 3.11
Launchers enhancement, with 61 module packs.

> Unofficial. Not made or endorsed by Akai, VCV or the miRack developer. miRack stops the MPC software
> while it runs and restarts it when you exit. Tested on an MPC Live III and a first-generation MPC One; use at your own risk.

## v1.5

- **First-generation MPCs:** miRack now also runs on 32-bit MPCs (One, One+, Live, Live II, X, X SE, Key 61, Key 37). Tested on the MPC
  One. The same download works on both generations, with the same patches. Expect smaller patches than on a Live III.
- Lights and lit buttons could show the colour of another light (such as Elements' play button). Fixed.
- The DSP percentage stays next to its label from 10% on.
- Fixed crashes: Presetovnik (Koralfx) with a preset CV outside 1-10 V, and Bene (dBiz) with its pad inputs outside 1-4 V.
  Arpeggiator Mk II (Amalgamated Harmonics) no longer mixes itself up with Arp31 and Arp32.
- **Left out** because they crash or freeze: Indra's Net (Qwelk), PolyGnome (Bacon Music) and IO-Clock (IO-Simple). A patch that uses one
  opens without it: don't save over such a patch if you want to keep it.
- **Updating:** merge the new `miRack` folder with the old one, don't replace it: your patches are in
  `Launchers/miRack/user/`. `run.sh` is replaced, so set any settings of yours again.

## v1.4

- **File > Open** and a module's **Load preset** now work by touch. The list used to close the moment it opened.
- **Save As** and **Save preset** show a window with the next free name filled in: tap Save, or type your own
  name on a USB keyboard. It asks before replacing a file.
- A message on the screen when something was saved, or could not be.
- Patches and presets with longer names could be missing from the lists; fixed.
- miRack runs on the MPC's four fast cores only (`FAST_CORES=1` in `run.sh`; 0 = all eight, as before).
- **Updating:** merge the new `miRack` folder with the old one, don't replace it: your patches are in
  `Launchers/miRack/user/`. `run.sh` is replaced, so set any settings of yours again.

## v1.3

- Five more module packs, 50 modules: Count Modula (30), Quantal Audio (9), Computerscare (5), 21kHz (3)
  and WhatTheRack (3).
- The author list in the module browser is now alphabetical whatever the capitals; names starting with a
  small letter used to come after Z.

## v1.2

- No more automatic saving every minute, to spare the SD card. The patch is still saved on exit
  (Exit to MPC, or holding STOP) and reopened next time; use Save As for patches you want to keep.
  A forced quit (holding STOP 5 s longer) loses changes since the last save.

## v1.1

- No log files by default, to spare the SD card. Set `LOGS=1` at the top of `Launchers/miRack/run.sh`
  to turn them back on for troubleshooting. Old `launch-log.txt` and `user/mirack-log.txt` files can be
  deleted.

## Install

1. Unzip and copy the `Launchers` folder to the top level of the MPC's **SD card** (merge with an existing
   `Launchers` folder if you have one).
2. On the MPC: Preferences > Enhancements > **Enable Enhancements**.
3. **Save your MPC project**, then open the mode menu, go to the page after the last page of modes and
   press **miRack**.

## Using it

- One finger: press, turn knobs, drag cables. Two fingers: scroll. Pinch: zoom (or the Zoom slider).
- **Right click** on the toolbar makes your next touch a right click (module menus, delete).
- Sound goes to the MPC's main outputs 1/2 automatically (44.1 kHz) through the Audio Out module.
- **DSP** on the toolbar shows how much of the audio time the modules use (red above 85%).
- Back to the MPC: **Exit to MPC** on the toolbar, **hold STOP for 1 s**, or **hold three fingers on the
  screen for 2 s**. Keep holding 5 s longer to force-quit.
- Patches: File > Save As suggests `Patch 001`, `Patch 002`, ... and saves in `Launchers/miRack/user/patches/`;
  File > Open lists them, newest first. The patch is also saved on exit and reloaded next time.
- Recordings (Recorder module, Aaron-MicroTools) are saved as 16-bit WAV in `miRack Recordings` at the
  top of the SD card, ready to load in the MPC's browser. The file is written when you stop recording.
- Logs for troubleshooting: `Launchers/miRack/launch-log.txt` and `Launchers/miRack/user/mirack-log.txt`.

Not yet: an on-screen keyboard (plug in a USB keyboard to type names), audio input, loading your own
samples into sampler modules.

## Licences and source

- miRack and VCV Rack source: BSD-3-Clause. Stock component graphics: CC BY-NC 4.0 (Grayscale),
  non-commercial use only. Bundled libraries: see `app/LICENSE-dist.txt`.
- Each module pack keeps its own licence file in its folder under `plugins/`. Several are GPL, and some
  panel graphics are non-commercial Creative Commons, so this release is free and must stay that way.
- Source for everything: this repository (the MPC changes), and for each module pack the exact upstream
  commit listed in [`ci/pins.tsv`](ci/pins.tsv) plus the small build fixes in [`ci/patches/`](ci/patches/).
- Packs left out because their repositories have no licence: RODENTMODULES, SubmarinePrototype,
  tnorris-BostonBrightonModules.
