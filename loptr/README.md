# Loptr

A phaser and flanger effect for the original OP-1 running Hundekraft, for issue
[#17](https://github.com/JasonBunting/op-1-tools/issues/17). Loptr is one of Loki's names.
Its plugin ID is `loptr`; it was `svipul` up to 0.2.1, and plugin.json's `upgrades_from` makes our core (3.3.2-vp15 or
later) load sounds saved with svipul as Loptr.

**Status: 0.4.0.** The DSP core with a plain working screen: page 1 at the left, the second values at the right, and
a strip beside the page each knob turns now. Mix moved to Shift + orange (it was white's page 2 up to 0.3.0; sounds
saved before read a different mix). Depth and manual read in real units. A full UI comes once the sound is settled.
Host tests pass.
First listen on the OP-1 (0.2.0, at the master on tape playback, headphones): all three modes sound right and
the screen works. No resource-monitor reading yet.

## Knobs

| Knob | Page 1 (LFO and CC targets) | Second value |
| --- | --- | --- |
| Blue | **Rate:** the sweep's speed, 0.02 to 10 Hz, exponential. Default 0.33 Hz | Push, page 2: **Mode** in three steps: 4-stage phaser, 8-stage phaser, flanger. Default flanger |
| Green | **Depth:** how far the sweep moves, shown as octaves of sweep: 0 is a still filter at manual; full sweeps the whole range, 8 octaves on the phasers and 6 on the flanger. Default 69% (4.1 octaves on the flanger, 5.5 on the phasers) | Push, page 2: **Spread** (master only): the right side's sweep 0 to 180 degrees ahead of the left. Default 90 |
| White | **Feedback:** -0.85 (left) to +0.85 (right), 0 at the centre, with a small dead band. Default +0.69 | None for now (the push does nothing) |
| Orange | **Manual:** where the sweep sits, low to high, shown as the range the sweep covers: milliseconds of delay on the flanger, the allpass frequency on the phasers. Default 33% (0.36-6.3 ms on the flanger, 71 Hz-3.2 kHz on the phasers) | Shift + turn: **Mix** in 21 steps of 5%: dry, 50% for the deepest notches, the wet alone (a vibrato in flanger mode). Default 70% |

The sweep stays inside its range: it runs from manual x (1 - depth) to that plus depth. Higher is a higher first
notch in every mode: the phasers' allpasses move from 40 Hz to 10.24 kHz, and the flanger's delay from 9.6 ms down to
0.15 ms.

Manual can only move the sweep within the room depth leaves it: at full depth the sweep already covers everything
and manual does nothing; at depth 0 manual alone places the still filter. The bar to the right of manual's value
shows that room: full at depth 0, empty at full depth.

Mix uses Shift + orange (`op1_fx_shift`, a kennel core from 2026-11-11 or later), which stores it in bits 8..14 of
word 7. White's Shift field shares that word, so white has no page 2; its push and Shift are free for the full UI.

Rate, depth, feedback and manual are on page 1 because they are the ones worth moving with the OP-1's LFOs. An LFO
on manual with depth at 0 is an external sweep. A Quad LFO in GATE mode then restarts the sweep on every note. One on
feedback moves the flanger between hollow and resonant. All four are smoothed (about 23 ms) and interpolated across
each block, so jumps don't click (host test: knob jumps every 20 ms step no harder than a slow sweep).

## Stereo

The synth and drum positions are mono. As the master effect, L and R each run their own phaser or flanger, with the
right side's sweep spread ahead of the left. The input's stereo image is kept: unlike Kári, nothing is summed, so
material that's opposite in the two channels doesn't cancel. With spread at 0, L and R behave identically. At 180,
the two sides' notches are opposite each other, which is widest but sums to mono least well. 90 is the usual
compromise.

## Design notes

1. **Phaser:** 4 or 8 first-order allpasses, `y = a (v - y1) + x1`, all with the same coefficient, plus feedback from
   the last stage to the input. Q8 states; the loop is clamped at full scale.
2. **Flanger:** a 512-sample ring per side, a linearly interpolated read, feedback written back into the ring.
   Feedback multiplies round toward zero, so silence settles to exact zeros (no +-1 limit cycle).
3. **Feedback** is bipolar and limited to 0.85. At high feedback the resonant peaks are loud by design (+9 dB at
   +0.8 in the flanger's comb at mix 50%); listen for whether a level trim is wanted.
4. **Mode change** clears the wet path, so switching mode while a sound plays starts the new effect from silence.
5. **State** lives in each position's FX scratch buffer (`op1_fx_scratch`), 2,252 bytes per position, cleared in
   `init`. Nothing in `.bss`.
6. **Cost:** no division, float or 64-bit arithmetic in the generated code (checked in the BF524 disassembly: no
   library calls); the per-sample loops compile to hardware loops. Per sample per side: about 40 instructions for
   the flanger, about 10 per stage for the phaser. Not yet measured on the OP-1 (resource monitor).

## Files

| File | What |
| --- | --- |
| `plugin/lp_dsp.h` | The DSP: LFO, sweep position, phaser, flanger, mix. Shared by the plugin and the host test. |
| `plugin/lp_tables.h` | Rate, allpass coefficient and delay tables, written by `gen_tables.py`. |
| `plugin/loptr.c` | The SDK adapter: knobs, positions, the mono and stereo callbacks, and the screen. |
| `plugin/lp_screen.h` | The screen's text: each knob's label and value, through the same laws as the DSP. Shared with the host test. |
| `plugin/loptr.svg` | The screen's still art: only the divider between the pages. |
| `plugin/test/host_test.c` | Host tests and the listening renders. |

## Build and test

Build with `tools/build.sh loptr` (makes `build/loptr.knl`, 8,768 bytes at 0.4.0; the screen's range and octave
text and the reach bar added 1,748 bytes of GUI code, nothing in the audio path but one mix conversion a block). Regenerate the tables with
`python loptr/plugin/gen_tables.py`. Host test and renders, in WSL from the repository root:

```bash
gcc -O2 -Wall -fsanitize=address,undefined -DLP_CHECK -I loptr/plugin loptr/plugin/test/host_test.c -lm -o /tmp/lp_test && /tmp/lp_test build
```

The renders land in `build/loptr/` (stereo WAVs, with `settings.txt` describing each).

## Still to do

1. Device test: load, listen at all three positions, and read the resource monitor at the master with the 8-stage
   phaser (then a `HARDWARE-TEST.md`).
2. The full UI, once the sound is settled; then the HTML manual.
