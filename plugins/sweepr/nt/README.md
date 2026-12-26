# sweepr for the disting NT

[sweepr](../README.md) as a plug-in for Expert Sleepers' disting NT: two EQ bands, each moved by its own LFO, into
the tape stage. It opens with A at 128 Hz, +18 dB (Q 2) and B at 320 Hz, -18 dB (Q 2.25), both sweeping 2 octaves up and down, free-running at 0.77
and 0.81 Hz, with the tape at full **Drive** and **Speed** and **Compression** at 20 %. On top of the desktop plug-in, each LFO can move its band's **gain** as well as its frequency. It
needs firmware **1.15 or later**. It has been tested against the desktop engine on a computer, not yet on a module.

## Install

As [tapr](../../tapr/nt/README.md#install), with `sweepr.o`: copy it into `programs/plug-ins` on the module's
MicroSD card, restart the module, check it under **Misc > Plug-ins > View info** and add the algorithm **sweepr**.

## The pots

| Press | Left pot | Center pot | Right pot |
|---|---|---|---|
| (it opens here) | **A Freq** | **LFO speed** | **B Freq** |
| the left pot | **A Freq** | **A Q** | **A Gain** |
| the left pot again | **A Rate** (or **A Division**) | **A Freq depth** | **A Gain depth** |
| the center pot | **B Freq** | **B Q** | **B Gain** |
| the center pot again | **B Rate** (or **B Division**) | **B Freq depth** | **B Gain depth** |
| the right pot | **A Freq** | **LFO speed** | **B Freq** |
| the right pot again | **Drive** | **Speed** | **Compression** |

The encoders reach every parameter. Inputs 5 to 12 modulate the main ones (below); any other can be modulated with
the module's own CV mapping.

## The LFOs

Each band has one (**LFO** turns it off):

- **Freq depth** (-4 to +4 octaves, +2 by default): how far it moves the band's frequency, up and down.
- **Gain depth** (-18 to +18 dB, 0 by default): how far it moves the band's gain, up and down from **Gain**. With
  **Gain** at 0 the band swings between a boost and a cut. A negative depth goes the other way: the band gets
  quieter as it rises.
- **Shape**, **Phase**: as on the desktop. Both depths follow the same LFO.
- **Sync** off (the default): it runs free at **Rate** (0.01 to 40 Hz). On: a cycle is **Division** long, in time with
  the clock.
- **LFO speed** (the **Both LFOs** page): multiplies both rates, x0.06 to x16 (x1 in the middle). With Sync on it goes in
  steps of two, so the LFOs stay in time.
- **LFO Link** (on the same page): B follows A's LFO, **B Phase** its offset (180: against A), with B's own depths.

While **Gain depth** is not 0 or a CV moves the gain, cuts shallower than 2.4 dB are wider than the same setting standing still, so a gain
that swings through 0 dB does not ring. Deeper cuts and all boosts are the same.

## Inputs 5 to 12: modulators

Patch an LFO, an envelope or any other CV into these. The **CV** page has eight slots, each with its **input**, what it
goes **to** and its **depth** (-100 to 100 %, 100 by default). They start as:

| Input | Goes to | A volt, at 100 % |
|---|---|---|
| 5, 9 | A Freq, B Freq | 1 octave |
| 6, 10 | A Q, B Q | twice as narrow |
| 7, 11 | A Gain, B Gain | 3.6 dB (5 V: 18 dB) |
| 8, 12 | A LFO rate, B LFO rate | twice as fast (with Sync off) |

A slot can also go to a band's **Freq depth** (0.8 octaves a volt) or **Gain depth** (3.6 dB), to **Drive**, **Speed**,
**Compression** or **Mix** (20 % a volt), to **Output** (3.6 dB), or **Off**. A CV adds to the setting and to the
band's own LFO; two slots with the same destination add up. The bands follow a CV within 2 ms. The tape's controls and
Output glide over 20 ms, so an LFO faster than about 8 Hz moves them less.

If another algorithm in the preset uses one of these inputs, set that slot to **Off** or to another input.

## Triggers and zaps

A trigger into input 3 (**Trigger input**, over 1 V) starts both bands' movement at that moment. **Trigger mode**, on
the same page, says what it does:

- **Restart** (the default): the LFOs run all the time, and each trigger puts them back at their start.
- **One shot**: the bands hold still until a trigger, then make one cycle of their **Shape** and hold its last value.
  **Random** and **Smooth Random** go somewhere new at each trigger.
- **Zap**: the bands hold still at their settings. A trigger throws them up by **Freq depth** and **Gain depth** at once, and
  they fall back, fast at first and then settling. **Shape** and **Phase** are not used. A negative depth zaps from
  below.

**Rate** (or **Division**, with **Sync** on) sets how long the cycle or the zap lasts: 0.77 Hz is 1.3 seconds, 4 Hz a quarter
of one. A trigger on the way starts it over. A band with its **LFO** off stays out of it. For a first zap: **Zap**, both
**Rate**s at 3 Hz, both **Freq depth**s at 4 octaves and **A Q** at 4.

If input 3 carries something else in your preset, set **Trigger input** to none or to another input.

## The clock

The **Clock** page sets what the synced LFOs follow:

- **Tempo**: the **Tempo** parameter (120 BPM by default).
- **Clock input**: pulses on the bus set as **Clock input**; **Clock pulse** says how long a pulse is (1/16 by
  default, or 1/8, 1/4, 1 Bar or 24 PPQN).
- **MIDI**: MIDI clock. Start puts the LFOs at the beginning.

With pulses, the LFOs stop when the clock stops. **Reset input** restarts every LFO on a trigger (over 1 V), the
free ones too, whatever the **Trigger mode**.

**Soft Clip** is on in a new sweepr, unlike on the desktop: it rounds peaks off from half of **0 dB level** up, and lets
nothing past that level.

Routing, **0 dB level**, mono and **Drive** to **Hard Clip** are as in [tapr](../../tapr/nt/README.md#patch-it)
(**Drive** goes to 100 % here, as on the desktop).

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Clean Sweep, Slow Wobble, Talking Mids, Dark Tape, Gain Swells, Gain Only, B Against A, In Time (clock), Still (CV only), Random, Zap (trigger), Zap Gain (trigger), Zap Up (trigger), Resync (trigger).

A preset sets the sound and leaves the routing, the CV inputs and the levels in volts alone. Those marked *(trigger)* wait for triggers at **Trigger input** (input 3), and the one marked *(clock)*
follows the **Clock** page. The menu then
shows the last one loaded in brackets. Change what you like and save the module's own preset: it keeps your changes, and
loading it does not load the menu's preset again.

## Build

`make -C plugins/sweepr/nt` makes `build/sweepr.o` (the toolchain: [tapr's README](../../tapr/nt/README.md#build)),
and `sh plugins/tapr/nt/sim/build.sh sweepr` makes `build/sweepr-sim.html`, the simulation. `sweepr_nt_tests` compares the plug-in with the
desktop engine and checks the gain depth, the CV inputs, the clocks and the triggers.
