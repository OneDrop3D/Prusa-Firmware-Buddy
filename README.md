<p align="center">
  <img src="doc/od3d/en/banner.webp" alt="PrintForge OS, custom firmware by OneDrop3D for Prusa CORE One and MMU3. Unofficial, open source. Three screens: Home, Before printing, Printing." width="880">
</p>

# PrintForge OS: custom firmware for Prusa CORE One

**[Website: screens, live demo and download](https://onedrop3d.github.io/PrintForge/en/)** · [Install guide](https://onedrop3d.github.io/PrintForge/en/install/) · [Themes](https://onedrop3d.github.io/PrintForge/en/themes/) · [MMU3](https://onedrop3d.github.io/PrintForge/en/mmu3/) · [Pen drawing](https://onedrop3d.github.io/PrintForge/en/pen/) · [Nozzle wiper](https://onedrop3d.github.io/PrintForge/en/nozzle-wiper/) · [Compare with Prusa’s firmware](https://onedrop3d.github.io/PrintForge/en/comparison/)

<p align="center">
  <a href="README.fr.md"><img src="doc/od3d/en/language.webp" alt="Lire cette page en français" height="46"></a>
</p>

<p align="center">
  <a href="https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/latest"><img src="https://img.shields.io/github/v/release/OneDrop3D/Prusa-Firmware-Buddy?label=stable&color=fa6831" alt="Latest stable version"></a>
  <a href="https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases"><img src="https://img.shields.io/github/v/release/OneDrop3D/Prusa-Firmware-Buddy?include_prereleases&label=newest&color=0097d4" alt="Newest version, beta included"></a>
  <a href="LICENSE.md"><img src="https://img.shields.io/badge/licence-GPLv3-44444d" alt="Licence: GPLv3"></a>
</p>

**PrintForge OS** (formerly “OneDrop3D firmware”) is an unofficial, open-source custom firmware for the Prusa CORE One, CORE One+, One+ Gen2 and CORE One L. It is Prusa's firmware (Prusa-Firmware-Buddy), with more added on top:

- a new touch interface;
- calibrations guided on the screen;
- much more control over the MMU3.

> [!CAUTION]
> **This is an unofficial project. It has no link with Prusa Research. You install it at your own risk.** Read the [disclaimer](#disclaimer) first.

**On this page:** [Versions](#two-versions) · [Screens](#screens) · [Features](#features) · [Compatibility](#compatibility) · [Install](#install) · [Go back to Prusa](#go-back-to-the-official-firmware) · [Disclaimer](#disclaimer) · [Build](#build)

## Two versions

| | Stable | Beta |
|---|---|---|
| **Version** | [od3d-9.2.1.55](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.55) | [od3d-9.2.1.64](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.64) |
| **Based on** | Prusa 9.2.1-alpha | Prusa 9.2.1-alpha |
| **Choose it** | to start with | only to test |
| **Languages** | English, Czech, French, German, Italian, Polish, Spanish | the same |

A beta is published **before** it has been tried on a printer. Stay next to the machine for the first prints, and read the notes of the version.

## Screens

The firmware's own code drew these screens, on a computer, with example data. They are not photos. Since then, the buttons of the Printing screen have changed: one icon and one word on each, and a Sleep button.

### Home and files

<p align="center">
  <img src="doc/od3d/en/home.webp" width="410" alt="Home screen: five MMU spools, slot 1 in the nozzle, slot 5 running low, the latest file with its picture and the Print now button, then Files, Temperatures and Control.">
  <img src="doc/od3d/en/files.webp" width="410" alt="Files on the USB drive: four files with picture, print time, weight and the colours of the spools they use.">
</p>

**Home** shows your spools, the latest file and the temperatures.<br>
**Files** shows a picture, the print time, the weight and the spools of each file.

### Before and during a print

<p align="center">
  <img src="doc/od3d/en/before-printing.webp" width="410" alt="Before printing: the file uses slot 1 for 33 g and slot 4 for 21 g. Options: speed, build plate, bed heat soak, nozzle settle wait, bed mesh.">
  <img src="doc/od3d/en/printing.webp" width="410" alt="Printing: 47 %, 1 h 52 left, ends at 21:35, slot 4 in use, next change in 12 minutes. Buttons: Speed, Live Z, Adjust, Pause, Stop print.">
</p>

**Before printing**, the printer picks the spools. In this example, slots 2 and 4 hold the same blue PLA. It takes slot 4: already started, and enough left.<br>
**While printing**, the part of the model still to print is grey.

### Spools and MMU3

<p align="center">
  <img src="doc/od3d/en/spool.webp" width="410" alt="Card of slot 1, white PLA, in the nozzle, about 640 g left. Buttons: Unload, PA 0.035, Change spool, Material and colour, Spool usage, Preload, Eject, Cut.">
  <img src="doc/od3d/en/rub-test.webp" width="410" alt="Result of the MMU rub test: 25 cycles, no error, 1 retry. The filament slips on the way in. Advice: set the pulley speed back to 95 mm/s.">
</p>

**Spool card**: everything you can do with a spool, in one place.<br>
**Rub test**: the MMU3 pushes the filament and pulls it back several times, then tells you where it slips.

### Calibration

<p align="center">
  <img src="doc/od3d/en/calibration.webp" width="410" alt="Calibration assistant: 17 tests with a coloured dot each, green for done, orange for to do, yellow for by hand. Two series: Accelerometer and Heating.">
  <img src="doc/od3d/en/pressure-advance.webp" width="410" alt="Pressure advance of slot 1: 0.0350 measured, confidence 87 out of 100, with three force curves.">
</p>

**Assistant**: green is done, orange is to do, yellow is done by hand.<br>
**Pressure advance (PA)**: the load cell measures the right value for each spool.

### Themes and errors

<p align="center">
  <img src="doc/od3d/en/themes.webp" width="410" alt="Import themes from the USB drive: three personal themes, Dawn, Forest and My workshop, and the Import all button.">
  <img src="doc/od3d/en/error.webp" width="410" alt="MMU error screen: FINDA didn't trigger, during loading of slot 3, with the link prusa.io/04101. Buttons: Retry, Slowly, Stop the print.">
</p>

**Themes**: bring your own colours and pictures. Text stays light on dark in every theme.<br>
**Errors**: what happened, at which step, and what you can do.

### Pen mode (CORE One only, experimental)

<p align="center">
  <img src="doc/od3d/en/pen-drawing.webp" width="410" alt="Drawing with a pen: the sheet with a blue star, 47 %, 4 minutes left, pen 2 of 3, blue. Buttons: Speed, Pressure, Pause, Stop print.">
  <img src="doc/od3d/en/pen-guide.webp" width="410" alt="Pen mode guide: put the base on the two rear pins and the A5 sheet against the top bar.">
</p>

The printer holds a pen and draws on an A5 sheet. The screen guides each step.

## Features

✅ = checked on the project's own printer. **Everything without this mark is still being tested.** The notes of each [version](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases) say what to try.

Everything below is in both versions, except the last list.

### The basics

**Interface**
- Four tabs: Home, Print files, Workshop, Settings. Use your finger or the knob.
- The header follows the task in progress while you look at other screens.
- Sleep mode: screen and lights off. They come back when you touch the screen or turn the knob.
- The motors can play a MIDI file from the USB drive.

**Calibration**
- An assistant runs the tests one after the other, then shows the numbers.
- ✅ Pressure advance measured by the load cell on printed lines, for each spool.
- Maximum flow and minimum temperature for each spool.
- With an accelerometer: critical speeds, damping, and a check of the input shaper filter.
- Nozzle expansion, part fan response, filament acceleration, XY skew.
- MPC control of the nozzle temperature. Optional and experimental: Prusa's PID stays the default.

**MMU3**
- One card per spool: load, preload, eject, cut, material, colour, filament left.
- The printer measures the length of the front PTFE tube. It can also look for a faster pulley speed that gives no error.
- The filament stays in the nozzle after a print. If the next print starts with it, there is no reload and the purge line is short.
- Spool join: when a spool runs out, another one takes over.
- Loading error during a print: you can stop the print from the error screen.
- MMU3 update from the front USB port of the printer, from [PrintForge](#install), or from a computer plugged into the MMU3 (✅ with PrusaSlicer).

**Printing**
- Five speeds: Quiet, Normal, Fast, Very fast, Ultra fast. Or set it by hand, up to 300 %.
- Cancel one object by touching it on a map of the bed.
- Change the chamber temperature at any time, even while it heats.
- Reuse the last bed mesh for a faster start (optional).
- Change Prusa's filament presets, and go back to Prusa's values when you want.
- Collision guard: the load cell pauses the print when the nozzle hits the part (off by default).
- Install a new version over the network, from PrintForge.

### Since version 9.1

**Interface**
- All our screens redrawn, with a status strip at the top: the action, its step, and Cancel when possible.
- Settings in 12 blocks.
- Illustrated themes, and your own themes (`.od3t` files): colours, picture, start-up picture, sounds, LED colour.
- Seven languages. Native speakers have not checked the translations yet.
- Screen and lights off while printing: hold the knob on Home or Printing. The print goes on.

**Spools and MMU3**
- Spools picked at the start of a print: same material and same colour as in the slicer. Between two identical spools, the printer takes the one already started if there is enough left.
- If no spool has the right colour, the slicer's order stays and the screen warns you.
- You can still change the spool while the printer heats up, until the first load.
- Spool join sets itself up for every print, between two spools of the same material and colour.
- For each new spool, the printer asks how much filament is left.
- MMU3 rub test.

**Printing and calibration**
- Speed, build plate, heat soak and bed mesh on one page before you print.
- Build plate choice: Prusa, Bambu 257 mm or CryoGrip. With a CryoGrip, the bed temperature follows the plate.
- Build plate alert: “Bump X… Y…: clean the sheet” when one point is much higher than the others. The print goes on.
- Quick calibration: only the essential tests, with one button.

**Crashes and errors**
- A crash shows its real cause and a code, from 60901 to 60907. The page [onedrop3d.github.io/e](https://onedrop3d.github.io/e/) explains each code.
- After the restart, a report is written on the USB drive: `OD3D_ERR.TXT`. It holds no password, no serial number, and no name of a printed file.
- A crash makes a soft sound, and none in Silent mode. A heating error keeps Prusa's alarm for 10 seconds, then a short beep.

**Pen mode** (CORE One only, experimental)
- The printer draws on an A5 sheet, with one or more pens.
- You prepare the drawing in the Pen tab of PrintForge: pictures, shapes, text.
- The printer guides you: place the sheet, mount the pen, set its height, change pens.
- You need a base for the sheet and a pen holder on the print head.

<p align="center">
  <img src="doc/od3d/en/printforge-pen.webp" width="760" alt="Pen tab of PrintForge: a blue star and two red waves in a black frame on an A5 sheet, three pens, about 4 minutes 30.">
</p>

### Since version 9.2

- **Based on Prusa 9.2.1-alpha**: more reliable X and Y homing, and several crashes fixed. The input shaper calibration is more accurate and no longer fails on a good measurement.
- **Your filament presets come first**: tick a box next to the nozzle, bed or chamber temperature, and your value replaces the one in the file. For PLA, the chamber stops at 38 °C.
- **A pause always says why** on the screen, and in `OD3D_PAUS.CSV` on the USB drive.
- **Collision guard** less sensitive: 1000, 600 or 400 g.
- **Printing screen**: one icon and one word on each button, and a Sleep button that turns off the screen and the lights.
- **Spools**: the colour asked by the slicer next to the spool in use.
- **LED bar**: it fills with the colour of the filament while it loads. You can go back to Prusa's lights in the Lights menu.

### Only in the beta

The latest betas have not been tried on any machine yet: read the notes of the version.

- **Nozzle wiper**: known printable models can be picked from a list.
- **Top vents**: automatic, manual or off, with your own lever position.
- **Copy a printer**: export the settings to a USB drive and import them on another printer of the same model.
- **Pressure advance**: steadier value, and its curve on the screen.
- **Smart home**: change the theme and the lights over the local network.
- **SimplyPrint**: the printer can connect to it instead of Prusa Connect.

- **Speed** (CORE One): higher X/Y ceilings, up to 600 mm/s and 25,000 mm/s², only for a file that asks for them. Not tried on a printer yet.
- **Spools**: printing and ramming temperatures of each spool, adjustable while printing.
- **MMU3**: the tube length has its own screen, measured cold; "Cancel" gets you out of a jam.
- **Sleep mode**: the automatic sleep works again.
- **Automatic updates**: this version can look for the next ones by itself (Settings, System, Update).
- **Fixes**: 45 defects found by our audit of 20 December, the blue screen of the pen mode, and the input shaper curves, live and in the summary.

## Compatibility

Each printer has its own file. Take the one with the exact name.

| Printer | File to download | State |
|---|---|---|
| **CORE One**, One+, One+ Gen2, with or without MMU3 | Stable: `coreone_release_boot_9.2.1-OD3D.55.bbf`<br>Beta: `coreone_release_boot_9.2.1-OD3D.64.bbf` | the project's printer is a CORE One with MMU3 |
| **CORE One L**, with or without MMU3 | Stable: `coreonel_release_boot_9.2.1_OD3D.55.bbf`<br>Beta: `coreonel_release_boot_9.2.1_OD3D.64.bbf` | not tried on a printer yet |
| **CORE One INDX** | Stable: `coreone_indx_release_boot_9.2.1_OD3D.55.bbf`<br>Beta: `coreone_indx_release_boot_9.2.1_OD3D.64.bbf` | not tried on a printer yet |
| **CORE One L INDX** | Stable: `coreonel_indx_release_boot_9.2.1_OD3D.55.bbf`<br>Beta: `coreonel_indx_release_boot_9.2.1_OD3D.64.bbf` | not tried on a printer yet |
| MK4, MK3.5, MK3.9, XL, MINI | none | not supported |

- GitHub builds all four files for each version and runs the automatic tests. This does not replace a test on a real printer.
- **Without MMU3**, the MMU3 features are simply not used.
- **INDX** has no MMU3: Prusa's tool changer takes its place. So the MMU3 features are not there, and neither are the load cell measurements per spool and the collision guard.
- The accelerometer tests need an accelerometer. Without one, the other features still work.

## Install

> [!IMPORTANT]
> The first time, you must break the appendix, a small seal on the xBuddy board. **You cannot undo this.** Read [Prusa's article](https://help.prusa3d.com/article/flashing-custom-firmware-core-one-l-core-one-mk4-s-mk3-9-s-mk3-5-s_814967) first: it shows how to do it. Prusa writes there that breaking the seal does not void the warranty, but that they disclaim liability for damage caused by a printer with a broken seal.

### With OneDrop PrintForge (the easiest way)

[PrintForge](https://github.com/OneDrop3D/PrintForge) is our free app for Mac (Apple Silicon), Windows and Linux. It picks the right file, then prepares the USB drive or sends the firmware over the network. It also updates the MMU3. To see the betas, tick “Allow beta versions”.

**[Download PrintForge](https://github.com/OneDrop3D/mises-a-jour/releases?q=printforge&expanded=true)**

<p align="center">
  <img src="doc/od3d/en/printforge-firmware.webp" width="760" alt="Firmware tab of PrintForge: choice of the printer, of the version, and the Allow beta versions box.">
</p>

### By hand

1. Download the file for your printer: [stable](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.55) or [beta](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/releases/tag/od3d-9.2.1.64). The names are in [Compatibility](#compatibility).
2. Copy it to a USB drive in FAT32 (MBR scheme). It must be the **only** `.bbf` file, not in a folder.
3. First time only: switch the printer off, unplug it, and break the appendix.
4. Plug in the drive and switch the printer on. Choose **FLASH**.
5. Same version or an older one: press reset, then press the knob once as soon as the logo appears. Choose **FLASH**.
6. Check the version: Settings, then Info. It ends with `OD3D.55` for the stable version, `OD3D.64` for the beta.

## Go back to the official firmware

You can go back at any time.

1. Take Prusa's file. Our releases include it: the files that start with `COREONE_` or `COREONEL`. You can also get it from [Prusa's website](https://help.prusa3d.com/downloads).
2. Put it alone on the USB drive.
3. Press reset, then press the knob once as soon as the logo appears. Choose **FLASH**.

## Disclaimer

This firmware is an **unofficial** project, independent of Prusa Research. Prusa Research does not support it and does not check it.

- It is provided **“as is”, without any warranty**, as stated in the GNU GPL v3 licence (sections 15 and 16). Nothing guarantees that it works, or that it suits a particular use.
- **You install it and use it at your own risk.** OneDrop3D and the contributors cannot be held liable for any damage, direct or indirect: to the printer, the MMU3, prints, property or people. This includes a possible loss of warranty.
- Breaking the appendix cannot be undone (see [Install](#install)).
- Prusa's safety features are kept: thermal runaway, minimum and maximum temperatures, nozzle fan monitoring. They do not replace your attention. Do not leave the printer running unattended.

## Build

You build it like Prusa's firmware, with Python 3.8 or newer. The preset chooses the printer: `coreone`, `coreonel`, `coreone_indx` or `coreonel_indx`.

```bash
python utils/build.py --preset coreone --build-type release --bootloader yes \
  --version-suffix=+0.OD3D --version-suffix-short=-OD3D+0 \
  -DDEVELOPMENT_ITEMS_ENABLED:BOOL=NO -DTRANSLATIONS_LIST:STRING='cs;de;es;fr;it;pl'
```

- The `od3d/main` branch is the stable version. For the beta, check out its tag, `od3d-9.2.1.64`.
- GitHub Actions builds and tests the published versions ([od3d.yml](.github/workflows/od3d.yml)).
- Prusa's own guides are unchanged: [doc/](doc/) and [tests/unit/README.md](tests/unit/README.md).
- Our notes, in French: [pen mode](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/STYLO.md), [personal themes](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/THEME_PERSO.md), [errors](https://github.com/OneDrop3D/Prusa-Firmware-Buddy/blob/od3d-9.2.1.64/doc/od3d/ERREURS.md).

## Credits and licence

- [Prusa Research](https://github.com/prusa3d/Prusa-Firmware-Buddy): the original firmware.
- [Marlin](https://marlinfw.org/): the heart of the 3D printing.
- [Klipper](https://www.klipper3d.org/): the input shaper code.

Source code under GNU GPL v3.0. Graphics and design under CC BY-NC-SA 4.0. The fonts have their own licence. See [LICENSE](LICENSE.md).

Prusa, CORE One and MMU3 are names used by Prusa Research. They appear here only to say which machines this firmware is made for.
