# blendprobe

A throwaway synth engine that answers three questions before building a plugin that blends two samples on the OP-1
itself (the idea comes from the Ultra 1.5.0 analysis in `local/ultrawave-1.5.0-analysis/`):

1. Can an engine read other synth slots' sampler recordings, and do they stay readable?
2. How long can work on the main loop run each pass before the OP-1 feels sluggish? And how fast is a fixed-point
   512-point FFT, the building block of a spectral blend?
3. How much of the big-buffer pool does the core actually grant (asked for 512 KiB) with the usual plugins installed?

It makes no sound. Its screen shows the numbers; see [HARDWARE-TEST.md](HARDWARE-TEST.md) for the steps.

Why a non-sampler engine: the packer refuses the main-loop service (and every other engine hook) on a `uses_sample`
engine, so a blending plugin that works in the background can't be a sampler engine. It has to read the sampler slots'
recordings from outside, which question 1 checks.

## Controls (its own screen)

1. **Blue turn:** the slice of work done every main-loop pass: 0, 1, 2, 5, 10, 20 or 50 ms. It keeps running on
   every screen, not only this one. It starts at 0 at every boot and isn't saved.
2. **Green push:** reset the counts and the clock measurement, and check the buffer again.
3. **Hold any key** with this engine selected: measures the CPU clock. Until then times assume 400 MHz.

## Screen

| Row | Shows |
| --- | --- |
| 1 | the version and the slot the probe is in |
| 2 | slice, main-loop passes a second, the longest time between two passes (max) |
| 3 | FFTs a second, cycles per FFT (wall time: includes audio interrupting it) |
| 4 | the CPU clock, measured or assumed |
| 5 | the big buffer's size, whether writing and reading it back matched, and how many slot scans have run |
| 6–8 | each slot 1–8, three to a row: `--` for no sample buffer, else the recording's length in seconds and a 4-digit fingerprint |

## Files

| File | What |
| --- | --- |
| `plugin/blendprobe.c` | The engine, its main-loop service and its screen. |
| `plugin/bp_dsp.h` | The FFT, recording length, fingerprint and clock maths. |
| `plugin/test/host_test.c` | Host test: the FFT against an exact DFT, the rest. |
| `plugin/bp_spectral.h` | The spectral blend (Ultra's method), fixed point, a frame at a time: ready to run in main-loop slices. |
| `plugin/test/blend_listen.c` | The listening test: four test sounds, crossfade and spectral blends at 25/50/75%, as WAVs. |
| `plugin/test/cycle_listen.c` | The cycle (body) blend listening test, floating point: pitch tracking, cycles, blends, WAVs. |
| `HARDWARE-TEST.md` | The device test. |

Build with `tools/build.sh blendprobe` (makes `build/blendprobe.knl`). Host test, in WSL from the repository root:

```bash
gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/host_test.c -lm -o /tmp/bp_test && /tmp/bp_test
```

Listening test, in WSL from the repository root (WAVs go to `build/blend/`):

```bash
gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/blend_listen.c -lm -o /tmp/bp_listen && /tmp/bp_listen build/blend
```

It blends a sung "ah" (130 Hz) with a plucked string (196 Hz), and a pad (220 Hz) with a bell (440 Hz), at 25, 50
and 75%, both as a plain crossfade and as the spectral blend. Checks: a sound blended with itself comes back within
66 dB (fixed-point rounding), 0% and 100% copy the sources exactly, nothing clips.

The spectral blend sounded like two sounds playing at once at every amount (heard 2026-12-01): it mixes the
spectra, so each sound keeps its own harmonics at its own pitch. Ultra uses it only for the attack.

Cycle blend listening test (Ultra's body method, in floating point to judge the sound first; WAVs go to
`build/cycle/`):

```bash
gcc -O2 -Wall -I research/blendprobe/plugin research/blendprobe/plugin/test/cycle_listen.c -lm -o /tmp/bp_cycle && /tmp/bp_cycle build/cycle
```

Each source is pitch-tracked (YIN), cut into one cycle every 256 samples, resampled to 2048 points, turned so its
fundamental starts at phase 0, and kept at unit loudness with the loudness as a curve. A blend mixes the two sources'
cycles at the same moment, takes the pitch in between on a log scale and the loudness in between, and plays it as a
wavetable band-limited to its pitch. Pairs: gull and bowed string, voice and pluck, voice and string; for each, the
originals, each source resynthesised alone (to hear what the cycle method itself does to a sound), and
cycle blends at 25, 50 and 75%.

Status: 0.1.1 (shorter screen rows: about 36 characters fit). Host test passes; packed against Hundekraft 3.3.2; run
on the OP-1 on 2026-12-01 (results below).

## Results on the OP-1 (2026-12-01, Hundekraft 3.3.2, 0.1.1)

1. **Other slots' recordings: readable.** From slot 3 the probe read slots 1, 2, 7 and 8. A new recording in slot 1
   showed at once (6.0 s, 61EE) and was unchanged after a restart.
2. **Only sample-engine slots survive a restart.** Before a restart slot 1 had 3.9 s and slot 5 had 0.5 s; after it
   both read 0.0, because slot 1's sound was on Dimension (and slot 5's presumably on another non-sample engine). With
   slot 1 on the sampler, its recording survived the restart. So the core loads a slot's recording at boot only when
   its sound uses a sample engine. Every slot has a sample buffer: empty ones read 0.0 0000, never `--`.
3. **CPU clock: 400.0 MHz**, measured from render call spacing.
4. **Big buffer: the full 512 KiB granted**, written and read back correctly, with the usual plugins installed.
5. **Main-loop slices** (passes a second, longest gap between passes, FFTs a second, how it felt: blue knob on slot 1's
   screen, T1/T2, keys):

   | Slice | Passes/s | Max gap | FFTs/s | Feel |
   | --- | --- | --- | --- | --- |
   | 0 ms | 102 | 29 ms | 0 | baseline |
   | 1 ms | 87 | 29 ms | 116 | fine |
   | 10 ms | 48 | 39 ms | 472 | fine |
   | 20 ms | 32 | 53 ms | 614 | fine |
   | 50 ms | 17 | 80 ms | 812 | fine, a tiny bit slower |

6. **A 512-point FFT costs about 425,000–485,000 cycles (about 1.1–1.2 ms)** as built here (wall time, including
   audio interrupting it). That is roughly 10x what it should cost; the build or SDRAM access is worth a look before
   the real plugin.
7. **Not tested:** recording to tape while the slice runs (tape flushing also runs on the main loop), and anything
   longer than 50 ms.

What it means for the blend plugin: background work in 20 ms slices is unnoticeable, 50 ms slices are fine while
waiting on a progress screen; a 3-second spectral blend's FFTs take about 4–6 seconds at those slices, the whole job
probably 10–30 seconds. The plugin can't be a `uses_sample` engine (no service hook there), so it reads the sampler
slots from outside, and its source slots must stay on a sample engine to be there after a restart.
