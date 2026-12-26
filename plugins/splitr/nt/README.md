# splitr for the disting NT

A high-pass and a low-pass filter in parallel, for Expert Sleepers' disting NT. The input goes into both; each has its
own **Freq**, **Q**, **Volume** and **Slope**, and CV can move the first three. Each also has an LFO, off to start
with. It opens with the low-pass at 100 Hz (Q 1.7) and the high-pass at 600 Hz (Q 1.3), both 24 dB/oct, which scoops
out the low mids between them. It needs firmware **1.15 or later**. It has been tested on a computer, not yet on a
module.

## Install

As [tapr](../../tapr/nt/README.md#install), with `splitr.o`: copy it into `programs/plug-ins` on the module's
MicroSD card, restart the module, check it under **Misc > Plug-ins > View info** and add the algorithm **splitr**.

## Patch it

It reads inputs 1 and 2 and **adds** both filters together to outputs 1 and 2. For mono, set **Right input** to none
on the **Routing** page. To split the sound, give **HP left output**, **HP right output**, **LP left output** and **LP
right output** an output each there (none by default): these carry one filter alone, after its **Volume**.

## The pots

| Press | Left pot | Center pot | Right pot |
|---|---|---|---|
| the left pot | **HP Freq** | **HP Q** | **HP Volume** |
| the left pot again | **HP Rate** (or **HP Division**) | **HP Freq depth** | **HP Volume depth** |
| the center pot | **LP Freq** | **LP Q** | **LP Volume** |
| the center pot again | **LP Rate** (or **LP Division**) | **LP Freq depth** | **LP Volume depth** |
| the right pot | **HP Slope** | **LP Slope** | **Output** |

## Controls

- **Freq**: 20 Hz to 20 kHz.
- **Q**: 0.3 to 16, the filter's gain at its frequency at every slope. 0.71 has no bump; 4 is a peak of 12 dB. A slope
  of 6 dB/oct has no Q.
- **Volume**: -60 (off) to +12 dB.
- **Slope**: 6, 12, 18, 24, 36 or 48 dB an octave. Changing it fades that filter out and in over a few milliseconds.
- **HP Invert**: turns the high-pass upside down. Where the two overlap they can cancel: at 12 or 36 dB/oct, both at the
  same frequency leave a deep notch there. This fills it in.
- **Output**, **Soft Clip** (on by default), **Hard Clip** and **0 dB level** (5 V): both clips hold every output within 0 dB level.

The display has each filter as modulated now, their sum over them, and a dot on each at its frequency and volume.

## The LFOs

Each filter has one, off to start with, so that only CV moves the filters. **HP LFO** and **LP LFO** turn them on, on the pages
of the same names; until then the LFO's pots and triggers do nothing:

- **Freq depth** (-4 to +4 octaves, +1 by default), **Q depth** (-4 to +4 octaves, 0) and **Volume depth** (-24 to +24 dB, 0):
  how far it moves each, up and down from the setting. A negative depth goes the other way. A filter with its **Volume** at
  -60 stays off.
- **Rate**, **Shape**, **Phase**, **Sync**, **Division** and **LFO Link** are as in
  [sweepr](../../sweepr/nt/README.md#the-lfos): free by default, or in time with the clock. With **LFO Link** on and **LP Phase**
  at 180 the two go against each other.
- A trigger into input 3 restarts them, runs them once or zaps, as in
  [sweepr](../../sweepr/nt/README.md#triggers-and-zaps). In a zap Q falls back as well, from its **Q depth**.
- The **Clock** page is [sweepr's](../../sweepr/nt/README.md#the-clock).

## Inputs 5 to 12: modulators

The **CV** page has eight slots, each with its **input**, what it goes **to** and its **depth** (-100 to 100 %, 100 by default).
They start as:

| Input | Goes to | A volt, at 100 % |
|---|---|---|
| 5, 9 | HP Freq, LP Freq | 1 octave |
| 6, 10 | HP Q, LP Q | twice as high |
| 7, 11 | HP Volume, LP Volume | 6 dB |
| 8 | Both Freq | 1 octave |
| 12 | Both Volume | 6 dB |

A slot can also go to a filter's **LFO rate** (twice as fast a volt, with **Sync** off), **Freq depth** (0.8 octaves)
or **Volume depth** (4.8 dB). A CV adds to the setting and to the filter's own LFO; slots with the same destination
add up. The filters follow it within 2 ms. To open a filter with an envelope, turn its **Volume** down and send the
envelope there: 8 V brings it up by 48 dB. If another algorithm in the preset uses one of these inputs, set that slot
to **Off**.

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Steep and Wide, Two Peaks, Notch, Notch Filled In, Low Pass Only, High Pass Only, LFO: Both Sweep, LFO: Trade Places, LFO: In Time (clock), LFO: Zap (trigger).

A preset sets the sound and leaves the routing, the CV inputs and the levels in volts alone. Those that start with *LFO* turn the built-in LFOs on; the others only move with a CV. *(trigger)* waits for
triggers at **Trigger input** (input 3), and *(clock)* follows the **Clock** page. The menu then
shows the last one loaded in brackets. Change what you like and save the module's own preset: it keeps your changes, and
loading it does not load the menu's preset again.

## Build

`make -C plugins/splitr/nt` makes `build/splitr.o` (the toolchain: [tapr's README](../../tapr/nt/README.md#build)),
and `sh plugins/tapr/nt/sim/build.sh splitr` makes `build/splitr-sim.html`, the simulation. `splitr_nt_tests` measures
the filters against the Butterworth formulas and checks the outputs, the CV inputs, the LFOs and the pots. The LFOs'
code is sweepr's (`plugins/sweepr/nt/Lfo.h`).
