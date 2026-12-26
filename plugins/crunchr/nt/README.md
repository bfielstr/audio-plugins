# crunchr for the disting NT

A multiband tape distortion for Expert Sleepers' disting NT. It needs firmware **1.15 or later**. It has been tested on a
computer, not yet on a module.

```
input -> crossover -+-> low:  Drive -> tape -> Mix -> Level -+
                    +-> mid:  Drive -> tape -> Mix -> Level -+-> sum -> soft clipper -> Mix -> Output
                    +-> high: Drive -> tape -> Mix -> Level -+
```

There are two ways to distort:

- **Level** (up to +36 dB) comes after the band's own tape curve, so it does not saturate that band any harder. It pushes
  the sum into the soft clipper, which all three bands share. A loud low band makes it crunch, and the mids and highs
  distort along with it: the bass squashes them and new tones appear between the bands.
- **Drive** (0 to 36 dB) saturates one band by itself, at about the same loudness. To distort only the lows, raise
  **Low Drive** and leave **Low Level** near 0.

The clipper bends the loudest peaks first and leaves quiet sounds almost clean. For less of it, turn all three Levels
down together. A band's **Mix** does not avoid it, only the main **Mix** does.

## Install

As [tapr](../../tapr/nt/README.md#install), with `crunchr.o`: copy it into `programs/plug-ins` on the module's MicroSD
card, restart the module, check it under **Misc > Plug-ins > View info** and add the algorithm **crunchr**.

## Patch it

It reads inputs 1 and 2 and **adds** its sound to outputs 1 and 2. For mono, set **Right input** to none on the
**Routing** page; that also halves the work for the module's processor. It uses more of it than sweepr, about twice as
much on a computer.

## The pots

One for each band: left low, center mid, right high.

| Press | Left pot | Center pot | Right pot |
|---|---|---|---|
| the left pot | **Low Level** | **Mid Level** | **High Level** |
| the center pot | **Low Drive** | **Mid Drive** | **High Drive** |
| the center pot again | **Low Mix** | **Mid Mix** | **High Mix** |
| the right pot | **Low split** | **High split** | **Mix** |

## Controls

- **Level**: -60 (off) to +36 dB; 0 by default.
- **Drive**: 0 to 36 dB; 6 by default.
- **Low Mix**, **Mid Mix**, **High Mix**: that band's tape curve against the band without it.
- **Low split**, **High split**: where the bands meet, 120 Hz and 2.5 kHz by default (24 dB/oct). They do not cross.
- **Mix**: everything, the clipper too, against the clean sound. Around 35 % with high Levels puts the crunch under it.
- **Output**: -24 to +12 dB, after the clipper. Raising Levels makes the sound louder as well, so turn it down here.
- **0 dB level** (5 V): the voltage the clipper holds the sound to, with **Output** at 0. Sharp edges can pass it a little.

The display has the bands between their splits: a bright line for each **Level** and a bar for how loud the band is after
it. The line across is the clipper's ceiling, and the box on the right is the sum: the further it rises over the line, the
more it crunches.

## Inputs 5 to 12: modulators

Nothing moves until a CV moves it. The **CV** page has eight slots, each with its **input**, what it goes **to** and its
**depth** (-100 to 100 %, 100 by default). They start as:

| Input | Goes to | A volt, at 100 % |
|---|---|---|
| 5, 6, 7 | Low, Mid, High Level | 6 dB |
| 8 | All Levels | 6 dB |
| 9, 10, 11 | Low, Mid, High Drive | 6 dB |
| 12 | All Drives | 6 dB |

A slot can also go to **Low split**, **High split** or **Both splits** (1 octave) or **Mix** (20 %). A CV adds to the
setting, up to the control's top, and slots with the same destination add up. If another algorithm in the preset uses one
of these inputs, set that slot to **Off**.

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Low Crunch, Mid Crunch, High Crunch, All Three Up, Square, Saturated Lows, Hot Tape, Parallel Crunch, Clean.

A preset sets the sound and leaves the routing, the CV inputs and the levels in volts alone. The menu then
shows the last one loaded in brackets. Change what you like and save the module's own preset: it keeps your changes, and
loading it does not load the menu's preset again.

## Build

`make -C plugins/crunchr/nt` makes `build/crunchr.o` (the toolchain: [tapr's README](../../tapr/nt/README.md#build)), and
`sh plugins/tapr/nt/sim/build.sh crunchr` makes `build/crunchr-sim.html`, the simulation. `crunchr_nt_tests` measures what
is described above: that the bands add up flat, what Level and Drive each distort, the CV inputs and the pots. The curve and
the oversampler are tapr's (`plugins/tapr/nt/NtEngine.h`).
