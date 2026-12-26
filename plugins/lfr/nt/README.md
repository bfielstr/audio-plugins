# lfr for the disting NT

Six random LFOs for Expert Sleepers' disting NT. Each picks a new voltage at its own rate and glides to it: a sample and
hold with slew. The six rates are slightly different, so the outputs drift against each other. It needs firmware
**1.15 or later**, and has been tested on a computer, not yet on a module.

## Install

As [tapr](../../tapr/nt/README.md#install), with `lfr.o`: copy it into `programs/plug-ins` on the module's MicroSD card,
restart the module, check it under **Misc > Plug-ins > View info** and add the algorithm **lfr**.

## Patch it

It needs no input. LFO 3 to 6 go to outputs 3 to 6 and are **added** to what is there. LFO 1 and 2 are off, as outputs 1 and 2
are where most algorithms play sound: give them an output on the **Routing** page to use all six. If another algorithm
uses outputs 3 to 6, move those LFOs there too. To move another algorithm inside the module, send an LFO to an **Aux** bus and choose that bus as the other's CV input; lfr
has to come before it in the preset.

## The pots

| Press | Left pot | Center pot | Right pot |
|---|---|---|---|
| (it opens here) | **Rate** | **Amplitude** | **Offset** |
| any pot | **Spread** | **Slew** | **Offset** |

## Controls

- **Rate**: how often a new voltage is picked, 0.01 to 20 times a second (0.3 by default). It moves all six.
- **Amplitude**: how far they go up and down from **Offset**, 0 to 10 V (5 V by default).
- **Offset**: -10 to 10 V. For 0 to 5 V, set both to 2.5 V. The outputs stop at -10 and 10 V.
- **Spread**: how far apart the rates are. At 20 % (the default) LFO 3 is 13 % slower than **Rate** and LFO 6 15 %
  faster, with the others between; at 100 % half and twice as fast. At 0 they turn at the same rate, each still with its own voltages.
- **Slew**: how much of the time is spent gliding. At 100 % (the default) they never stop; at 50 % each glides, then holds;
  at 0 they step.

The random voltages come in the same order each time the algorithm is loaded.

The **CV** page has an input for **Rate** (1 V: twice as fast), **Amplitude** and **Offset** (1 V adds 1 V). They are off until
you choose an input.

The display shows the last few cycles of each LFO that has an output (four at first), from -10 to 10 V.

## Presets

The first page, **Presets**, has one setting: turn it to a name and press to load it.

Default, Slow Drift, Small Wander, Glide and Hold, Steps, 0 to 5 V, 0 to 10 V, Far Apart, Restless.

A preset leaves the inputs and outputs alone.

## Build

`make -C plugins/lfr/nt` makes `build/lfr.o` (the toolchain: [tapr's README](../../tapr/nt/README.md#build)), and
`sh plugins/tapr/nt/sim/build.sh lfr` makes `build/lfr-sim.html`, the simulation. `lfr_nt_tests` measures the rates, the
voltages, how they move, the presets and the pots.
