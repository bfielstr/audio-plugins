# voidr for the disting NT

A huge reverb for Expert Sleepers' disting NT, after the kind known as a black hole. Its three main controls are those of
the Black Hole program on Happy Nerding's FX Aid: **Decay**, **Gravity** and **Tone**. **Shimmer** can be added to it. The code is its own, and it has not
been compared with an FX Aid by ear. It needs firmware **1.15 or later**, and has been tested on a computer, not yet on a
module.

```
input -> smear -> a long delay, 16 taps a side -> smear -> 8 delays in a loop -> Tone -> Mix -> Output
                  (Predelay, Gravity)                      (Decay, Damping)
```

To spare the processor the reverb runs at half the sample rate, so its tail ends at about 11 kHz. The dry sound does not go
through that.

## Install

As [tapr](../../tapr/nt/README.md#install), with `voidr.o`: copy it into `programs/plug-ins` on the module's MicroSD
card, restart the module, check it under **Misc > Plug-ins > View info** and add the algorithm **voidr**. It takes 1.2 MB of
the module's memory.

## Patch it

It reads inputs 1 and 2 and **adds** its sound to outputs 1 and 2. For one input, set **Right input** to none on the
**Routing** page: the reverb is still stereo.

## The pots

| Press | Left pot | Center pot | Right pot |
|---|---|---|---|
| the left pot | **Decay** | **Gravity** | **Tone** |
| the center pot | **Size** | **Predelay** | **Mix** |
| the center pot again | **Shimmer** | **Mod depth** | **Output** |

Press the right pot to **Freeze** the tail, and again to let it go.

## Controls

- **Decay**: 0.3 s to minutes, then **Infinite** at the top (7 s by default). At Infinite new sound still comes in and piles up
  to a ceiling. With a large **Size** the shortest settings last longer than they say: the delays themselves take that long.
- **Gravity**: the shape of the sound's arrival. At 100 % it is there at once, at 0 it is a wall as long as the space, and at
  -100 % it swells up to the end and then dies away. 40 % by default.
- **Tone**: darker to the left, thinner to the right.
- **Size**: how long the delays inside are, and how long **Gravity**'s swell lasts (0.1 to 1.5 s). Turning it bends the
  pitch of the tail.
- **Predelay**: 0 to 1000 ms.
- **Mix**: at 50 % both the sound and the reverb are at full level; below that the reverb goes down, above it the sound.
- **Shimmer**: plays part of the tail an octave up (right) or down (left) each time it comes round, so it climbs or sinks.
  Off in the middle, where it starts. It takes a **Decay** of some seconds to build up.
- **Freeze**: holds the tail and lets no new sound into it.
- **Damping**: how much sooner the highs die than the lows.
- **Mod depth**, **Mod rate**: the delays drift, for a chorus in the tail. Off by default. At Infinite it slowly wears
  the highs away.
- **Output**: -24 to +12 dB.

The display is what one short sound turns into over the next eight seconds. The box on the right is how loud the reverb is.

At 96 kHz the longest delays do not fit in the memory, so **Predelay** and the largest sizes stop at about half.

## Inputs 5 to 12: modulators

Nothing moves until a CV moves it (or **Mod depth** is up). The **CV** page has eight slots, each with its **input**, what it
goes **to** and its **depth** (-100 to 100 %, 100 by default). They start as:

| Input | Goes to | A volt, at 100 % |
|---|---|---|
| 5 | Decay | 20 % of its range |
| 6 | Gravity | 20 % |
| 7 | Tone | 20 % |
| 8 | Size | 20 % |
| 9 | Predelay | 200 ms |
| 10 | Mix | 20 % |
| 11 | Freeze | a gate: on over 1 V |
| 12 | Shimmer | 20 % |

A slot can also go to **Mod depth** (20 % a volt).

A CV adds to the setting, up to the control's ends, and slots with the same destination add up. If another algorithm in the
preset uses one of these inputs, set that slot to **Off**.

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Falling In, Backwards, Wall, Hall, Small Metal, Dark Matter, Thin Air, Shimmer Up, Shimmer Down, Rising Choir, Seasick, Never Ends.

A preset sets the sound and leaves the routing, the CV inputs and the levels in volts alone. The menu then
shows the last one loaded in brackets. Change what you like and save the module's own preset: it keeps your changes, and
loading it does not load the menu's preset again.

## Build

`make -C plugins/voidr/nt` makes `build/voidr.o` (the toolchain: [tapr's README](../../tapr/nt/README.md#build)), and
`sh plugins/tapr/nt/sim/build.sh voidr` makes `build/voidr-sim.html`, the simulation. `voidr_nt_tests` measures what is
described above: the decay times, Gravity's shapes, that Infinite and Freeze hold, how smooth the tail is, the CV inputs and
the pots.
