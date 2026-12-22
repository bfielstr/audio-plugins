# tapr

tapr is a tape saturator: **Drive** into a fast leveller and a clipper that holds the level, then a softer
top as the tape **Speed** comes down, and a three-band **Cut** EQ. The leveller and the EQ can each sit
before or after the saturation. It is the tape stage of [sweepr](../sweepr/README.md) on its own, with
the EQ and the two placements added. Install instructions are in the [top-level README](../../README.md).
There is also a version for the disting NT Eurorack module: [nt/README.md](nt/README.md).

![tapr](../../docs/tapr/ui_tapr.png)

## How to use it

1. Put tapr on a bass, a drum bus or a synth and press play. A new instance is the tape at **Drive**
   75 %, **Speed** 80 %, **Compression** 35 %: thick odd harmonics at a steady level.
2. Turn **Drive** for how hard the tape is pushed: clean and quieter at the bottom, saturated and held
   from about a third up. There is no makeup gain, so more drive is louder until it saturates. Past 100 %
   it goes on towards a square wave that even quiet passages and tails reach.
3. **Compression** sets how much the leveller holds the level. **Pre** (before the curve, the classic
   tape): more is softer, quieter and cleaner, and at 0 a high **Drive** clips a sine to a square wave.
   **Post** (after the curve): the curve stays as hard and the leveller rides the result down.
4. **Speed** lower for a darker tape (a high shelf after the curve).
5. Shape it with **Cut**: **Lo**, **Mid** and **Hi** and where each sits (**Lo Freq**, **Mid Freq**,
   **Hi Freq**), after the tape (**Post**) to colour the saturated sound, or before it (**Pre**) so a boost
   saturates first and a cut stays cleaner. Drag **LO**, **MID** and **HI** on the display too.
6. **Mix** blends in the dry sound, **Output** sets the level.

Point at any control for help in the info box at the bottom (**?** also switches on hover tooltips).

## The display

- At the left, the response of **Speed**'s shelf (with **Tape** on) and the three **Cut** bells (with
  **Cut** on), +18 to -18 dB from 20 Hz to 20 kHz. Drag **LO**, **MID** or **HI** sideways for its
  frequency and up and down for its gain; a double-click (or a right click) puts it back.
- At the right, the tape's curve, with two markers at the level reaching it while audio plays, and the
  leveller's gain.
- At the top, where the leveller and the EQ sit (**Pre** or **Post**).

## Controls

**TAPE**

- **Tape** (on by default): the tape stage. Off, only the **Cut** EQ shapes the sound. Switching it fades
  over 10 ms.
- **Drive** (0 to 200 %, 75 % by default): the gain into the curve, -10 dB at 0 %, +50 dB at 100 %, +110 dB
  at 200 % (0.6 dB a percent all the way). Up to 100 % it is the measured tape; past it the leveller and the
  curve hold the level and the aliasing where 100 % has them (a loud signal is already clipped flat there),
  and what grows is how far down the clipping reaches: at 200 % a -70 dBFS tone comes out at about -12 dBFS,
  so a tail or the noise floor between notes is lifted up to the held level. Silence stays silent.
- **Speed** (0 to 100 %, 80 % by default): the tape speed, a high shelf after the curve: at 100 % almost
  flat (-2 dB at the very top, a little lift around 10 kHz), at 80 % -10 dB from about 15 kHz, at 0 %
  -48 dB above 2 kHz.
- **Compression** (0 to 100 %, 35 % by default): the leveller (2 ms attack, 21 ms release): the higher,
  the lower it holds the level.
- **Comp** (**Pre** by default): where the leveller sits, **Pre** (before the curve) or **Post** (after it).

**CUT**

- **Cut** (on by default): the three bells. At 0 dB each does nothing.
- **Lo** (-18 to +18 dB, 0 by default): a broad bell (Q 1); **Lo Freq** (20 to 600 Hz, 126 Hz by default)
  is where it sits.
- **Mid** and **Mid Freq** (150 Hz to 6 kHz, 983 Hz by default).
- **Hi** and **Hi Freq** (1.5 to 20 kHz, 9.8 kHz by default).
- **Place** (**Post** by default): the EQ after the tape (**Post**) or before it (**Pre**).

**OUTPUT**

- **Mix** (100 % by default): the effect against the untouched input, kept in time with each other (no
  comb filtering).
- **Output** (-24 to +12 dB, -4.4 dB by default): the overall level.

- **Soft Clip** and **Hard Clip** (off by default): the end of the chain. Soft Clip rounds peaks off from
  -6 dBFS up to 0 dBFS; Hard Clip lets nothing above 0 dBFS out (after Soft Clip when both are on).

The **Basic** page has the display, **Drive**, **Speed**, **Compression**, **Lo**, **Mid** and **Hi**,
**Mix**, **Output**, **Soft Clip** and **Hard Clip**; **Advanced** shows everything.

## How it works

```
input -> [Cut, Pre] -> 4x up -> Drive -> [leveller, Pre] -> clipper -> [leveller, Post] -> 4x down
      -> DC blocker -> Speed's shelf -> [Cut, Post] -> Mix (with the input, delayed as much) -> Output
      -> smacheratr (off by default)
```

**The tape** is a classic tape saturation, measured knob by knob (sines from -72 to 0 dBFS, noise and
level steps) and matched: the gain and the odd harmonics of a 100 Hz sine within about 1 dB at every level
and setting measured. **Drive** is a gain of -10 to +110 dB (the measured -10 to +50 dB up to 100 %); the leveller is a peak follower on both
channels together (2 ms attack, 21 ms release) and a gain of 1 / (1 + 3.21 x **Compression** x the
level); the clipper follows a sine up to its top, then stays flat at half of full scale (slope 1 at 0,
odd harmonics, a hint of even ones at about -60 dB), anti-aliased with its antiderivative at four times
the sample rate. **Speed**'s shelf is a second-order high shelf fitted at 18 positions of the knob. The
shapes are in sweepr's `src/core/TapeShape.h`, shared by both plug-ins.

**The Cut EQ** is three fixed bells, measured the same way and matched to within a few thousandths of a
dB: Q 1 at 126 Hz, 983 Hz and 9.8 kHz (the frequencies' defaults; here they move), a boost and the cut
of the same size exact mirrors, at the sample rate (`src/core/CutShape.h`).

Projects and presets saved with tapr 0.33.0 or earlier keep **Drive** at the percent it had (the range went
from 0 to 100 % to 0 to 200 % in 0.34.0), so they sound as they did. Host automation of **Drive** recorded
before 0.34.0 is stored by the host on the old range and plays back twice as hard (a lane drawn from 0 to
100 % now reads 0 to 200 %): redraw it if a project automates it.

## Presets

The **Presets** menu in the header starts with **Init** (every control at its default) and has these
factory presets: *Tape*: Default, Hot Tape, Soft Tape, Square Clip, Bus Glue; *Cut*: Warm Body, Mid Grit,
Telephone. Save your own with **Save As...**, and use **Save as Default** to make every new tapr start
from the current settings. The menu is described in the [top-level README](../../README.md#presets).

## Latency

tapr's own latency is constant whatever the settings: the oversampling's filters, 37 samples at 48 kHz.
smacheratr at the end adds its own (85 samples at 48 kHz at its default 4x Oversampling, also while it is
off). The host is told and compensates.

## CPU

The defaults take about 1 % of one core at 48 kHz stereo, about 2 % with smacheratr at the end on.
