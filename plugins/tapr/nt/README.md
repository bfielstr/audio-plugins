# tapr for the disting NT

[tapr](../README.md) as a plug-in for Expert Sleepers' disting NT: the same tape, leveller and Cut EQ, in
stereo or mono. It needs firmware **1.15 or later**. It has been tested against the desktop engine on a
computer, not yet on a module.

## Install

1. Get `tapr.o`: build it (below).
2. On the module, open the **Misc** menu, then the MicroSD card's sub-menu, and enter **USB disk mode**. The
   module restarts and the card shows up on the computer as a drive (audio stops meanwhile). Or take the card
   out and use a card reader.
3. Copy `tapr.o` into `programs/plug-ins` on the card. Make the folders if they are not there.
4. Eject the drive and restart the module: it looks for plug-ins as it starts.
5. Check it under **Misc > Plug-ins > View info**: `tapr.o` should be listed as passed.
6. Add the algorithm **tapr** to a preset.

To update it, replace the file and restart.

## Patch it

By default it reads inputs 1 and 2 and **adds** to outputs 1 and 2. The **Routing** page changes that: set
**Right input** to none for mono (it then costs about half as much, and both outputs carry the same), and an
output's mode to replace when tapr works in place on a bus another algorithm feeds.

**0 dB level** (Output page, 5 V by default) is the voltage that counts as full scale: a 10 V peak-to-peak
oscillator reaches the tape as a full-scale signal does in a DAW. Lower it to drive quiet signals harder at the
same Drive. **Hard Clip** holds the output within that voltage.

Any control can be modulated by CV with the module's own mapping. Moves are smoothed over 20 ms.

## Controls

The pots are **Drive**, **Speed** and **Compression**. Press any of them for **Lo**, **Mid** and **Hi**; press
again to go back. The encoders reach every parameter:

- **Tape**: Drive (0 to 200 %), Speed, Compression, Comp (Pre or Post), Tape (on or off)
- **Cut**: Lo, Mid, Hi, Lo Freq, Mid Freq, Hi Freq, Place (Pre or Post), Cut (on or off)
- **Output**: Mix, Output, Soft Clip, Hard Clip, 0 dB level

The defaults and ranges are the desktop plug-in's. The display has the response of Speed and the Cut EQ, the
tape's curve with a marker at the level reaching it, and the leveller's gain at the right. Some of the
desktop's presets are on the **Presets** page; type the others' values in and save them in a disting NT preset.

The delay through it is the oversampling's: 37 samples at 48 kHz, Mix's dry sound included.

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Hot Tape, Soft Tape, Square Clip, Bus Glue, Warm Body, Mid Grit, Telephone.

A preset sets the sound and leaves the routing, the CV inputs and the levels in volts alone. The menu then
shows the last one loaded in brackets. Change what you like and save the module's own preset: it keeps your changes, and
loading it does not load the menu's preset again.

## Build

With the [GNU Arm Embedded toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
(`arm-none-eabi-c++`; Homebrew: `brew install --cask gcc-arm-embedded`):

```sh
make -C plugins/tapr/nt      # makes plugins/tapr/nt/build/tapr.o
```

`tapr_nt_tests` (built with the other tests) runs the plug-in behind a stand-in for the firmware and compares
it with the desktop engine at 32, 44.1, 48 and 96 kHz.

## Simulation

`sh plugins/tapr/nt/sim/build.sh` makes `build/tapr-sim.html`, a page that runs `TaprNt.cpp` itself (as WebAssembly) with the
module's pots, encoders and display, sounds to put through it, and a scope. The module's own fonts and
menus are approximated, and it says nothing about the CPU load on the module.
