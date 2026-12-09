# Norn

A synth engine for the original OP-1 running Hundekraft 3.3.2, built from the synthesis models of Mutable
Instruments' [Plaits](https://pichenettes.github.io/mutable-instruments-documentation/modules/plaits/manual/). Not a
Mutable Instruments product.

**Status: prototype 0.8.1 (needs our custom core, 3.3.2-vp13 or later; 0.5.2 runs on the official core).** Nine
models, chosen with blue: the waveshaper (31%), two-operator FM (24% of the CPU for six voices), the formant model
(25%), wave terrain (31%), and, not yet measured on the device, filtered noise, virtual analog, phase distortion,
the kick (Plaits' analog bass drum; all four new in 0.7.0) and, new in 0.8.0, modal (Plaits' modal resonator: 24
struck resonators, their inner loop hand-written in Blackfin assembly; about 30% by the simulator). The plugin is
about 118 KB, most of it Plaits' wavetables for three of wave terrain's terrains. 0.5.0 adds the screen
("Three Keepers", `design/Claude-UI-Handoff.md`) with Astra's three keepers (0.5.2).

The [manual](manual/manual.html) covers playing it; this README is the short version, plus building and testing.

## Controls

Blue chooses the **model**, one per click, alphabetically by its screen name: 2-OP FM, ANALOG, FORMANT, KICK, MODAL, NOISE, PHASE, SHAPER, TERRAIN
(`plugin/norn_models.h`; the core call `op1_engine_knob_order`, custom core 3.3.2-vp13). A sound saves the model's
permanent id, so adding models never changes a saved sound. An LFO on blue sweeps the models in id order.

| Knob | Waveshaper | FM | Formant | Wave terrain |
| --- | --- | --- | --- | --- |
| Green | **Harmonics:** the waveshaper curve. Centre is none; left and right bend the wave in different ways | **Harmonics:** the frequency ratio of the two sines, stepping through musical ratios (left: below the note, right: up to 8 times it) | **Harmonics:** the second formant, 2 octaves below the first (left) to 2 above (right); left of centre the note's own buzz also comes through | **Harmonics:** the terrain, morphing through eight: five made of formulas, then three made of Plaits' wavetables |
| White | **Timbre:** the wavefolder. Further right folds the wave back on itself, brighter and buzzier | **Timbre:** how hard one sine bends the other, from a pure tone to bright and clangy | **Timbre:** the formant, low to high (33 Hz to 4.2 kHz), the same whatever note you play: vowel-like sweeps | **Timbre:** the size of the circle traced over the terrain, small and soft (left) to large and rich (right); smaller on high notes |
| Orange | **Morph:** the wave's slope, a triangle at the left to a ramp at the right | **Morph:** feedback. Centre is none; left roughens the pitch, right adds grit, both noisy at the ends | **Morph:** the pulse that carries the formant, narrow and thin (left) to wide and full (right); low notes only, higher ones keep a middle shape | **Morph:** where the circle sits on the terrain, sliding it across (and shrinking it towards the edges) |

| Knob | Noise | Analog | Phase | Kick | Modal |
| --- | --- | --- | --- | --- | --- |
| Green | **Harmonics:** the filter: low-pass (left) through band-pass (centre) to high-pass (right) | **Harmonics:** the saw's detune: none, a fifth, an octave, an octave and a fifth, two octaves, either way | **Harmonics:** the bending wave's frequency, a ratio of the note (flat at musical ratios) | **Harmonics:** punch: the attack's pitch kick, then the drum's pitch push, then overdrive (right half) | **Harmonics:** structure: the partials bunched and bell-like (left), in tune like a string (about a quarter of the way), spread and metallic (right) |
| White | **Timbre:** the clock: slow, stepped noise (left) to plain white noise (right) | **Timbre:** the square: silent (left), its width, then hard sync sweeping up 4 octaves (right) | **Timbre:** how far the phase is bent: a plain sine (left) to bright and buzzy (right) | **Timbre:** tone: dark (left) to bright with the click let through (right) | **Timbre:** brightness: a soft, dark strike whose high partials die fast (left) to a bright, ringing one (right) |
| Orange | **Morph:** resonance: a broad hiss (left) to a whistling tone at the note (right) | **Morph:** the saw: notched (left), a triangle-saw (centre), a narrowing spike (right) | **Morph:** the bending wave's slant and the phase's asymmetry | **Morph:** decay: a short thump (left) to a long boom (right) | **Morph:** damping: a short knock (left) to a long ring (right) |

The envelope (T2), effects (T3) and LFO (T4) work as with any synth.

The screen: the model and the three knobs across the top (label, value, and a track with its ends and centre; the
solid marker is the knob as set, a hollow one below shows where T4 is moving it). Below, three keepers hold the green,
white and orange threads, woven by the knobs; small diamonds mark where threads cross. Turning a knob rings its
keeper's hand; playing notes runs a highlight along the threads. The weave is an illustration of the settings, not a
waveform.

## Files

| Path | What |
| --- | --- |
| `plugin/norn.c` | The engine: the model choice, knobs, notes, velocity. |
| `plugin/norn_screen.c`, `plugin/norn.svg` | The screen; the SVG holds the figures. |
| `plugin/gen_figures.py` | Writes `norn.svg` from Astra's `design/norn-figures.svg` in the subset R246 draws. |
| `plugin/norn_weave.h` | The weave's geometry in integers (the mockup's formulas). |
| `plugin/norn_activity.h` | Which notes play, from the engine to the screen. |
| `plugin/ws_dsp.h` | The waveshaper in integers, ported from Plaits; its header lists every change from Plaits. |
| `plugin/fm_dsp.h` | The two-operator FM in integers, ported from Plaits; its header lists every change from Plaits. |
| `plugin/gr_dsp.h` | The formant model (Plaits' granular formant oscillator) in integers; its header lists every change. |
| `plugin/wt_dsp.h` | Wave terrain in integers, ported from Plaits; its header lists every change. |
| `plugin/nz_dsp.h`, `plugin/va_dsp.h`, `plugin/pd_dsp.h`, `plugin/bd_dsp.h` | Filtered noise, virtual analog, phase distortion and the kick in integers, ported from Plaits; each header lists every change. |
| `plugin/md_dsp.h`, `plugin/md_modes.S` | Modal in integers, ported from Plaits (the header lists every change); its 24 resonators run in Blackfin assembly on the OP-1, the same bits as the C in the header. |
| `plugin/nr_math.h` | Shared integer maths for the newer models (multiplies without 64-bit library calls, reciprocals, exponentials). |
| `plugin/ws_tables.h`, `plugin/fm_tables.h`, `plugin/gr_tables.h`, `plugin/wt_tables.h` | The curves, FM ratios, note steps, terrain quotients and wavetables, generated by `plugin/gen_tables.py` (mostly from Plaits' `resources.cc`). |
| `plugin/norn_level.h` | The voice level. |
| `plugin/test/host_test.c` | Host test of every model: pitch, the start of a note, every knob corner, level, block edges, a steal; writes WAVs. |
| `plugin/norn_models.h` | Blue's model ids, names and alphabetical order. |
| `plugin/test/models_test.c` | Host test of the ids and order: valid for the core, alphabetical, older sounds unchanged. |
| `plugin/test/models2_test.c` | Host test of the newer models for safety: every note and knob corner, jumps, retriggers, the kick dying away, modal's long ring and its headroom under fast strikes. |
| `plugin/test/md_asm_test.c`, `plugin/test/bfin_start.S` | Runs on a Blackfin simulator: modal's assembly against its C, bit for bit, and its cost. |
| `plugin/test/weave_test.c` | Host test of the weave against the mockup; writes SVG previews. |
| `plugin/test/ref_compare.cc` | Compares the port with Plaits' own engines by spectrum, 375 settings a model. |
| `plugin/test/ref_compare2.cc` | The same for the newer models (noise, analog, phase, kick, modal). |
| `manual/` | The manual (`manual.html`, its style and key images; screenshots go in `img/`). |
| `HARDWARE-TEST.md` | The device test. |

## Build and test

Build with `tools/build.sh norn` (makes `build/norn.knl`). Tests, in WSL from the repository root (WAVs go to
`build/`):

```bash
gcc -O2 -Wall -I norn/plugin norn/plugin/test/host_test.c -lm -o /tmp/norn_test && /tmp/norn_test build
gcc -O2 -Wall -I norn/plugin norn/plugin/test/weave_test.c -lm -o /tmp/norn_weave && /tmp/norn_weave build
gcc -O2 -Wall -I norn/plugin norn/plugin/test/models_test.c -o /tmp/norn_models && /tmp/norn_models
gcc -O2 -Wall -I norn/plugin norn/plugin/test/models2_test.c -lm -o /tmp/norn_models2 && /tmp/norn_models2
```

Modal's assembly is checked against its C on a Blackfin instruction simulator (bcore's `emu`; any simulator with
libgloss's `EXCPT 0` calls), bare metal with the Blackfin toolchain:

```bash
bfin-elf-gcc -O2 -ffreestanding -nostdlib -nostartfiles -e __start -I norn/plugin norn/plugin/test/bfin_start.S \
    norn/plugin/test/md_asm_test.c norn/plugin/md_modes.S -lgcc -o /tmp/md_asm_test
emu --count-packets /tmp/md_asm_test
```

It prints `mismatches 0`. Built again with `-DREPS=200`, the packet count's growth over 200 is the resonators' cost a
block (about 21,000 with all 24 on). On the simulator the whole model takes about 22,000 packets a block held still,
27,000 with a knob moving and 30,000 while a strike also rings, against about 28,000 for wave terrain (31% on the
device).

The comparison with Plaits needs the Mutable Instruments source (`MI`, here a WSL path):

```bash
MI=/mnt/d/src/mutable-instruments
g++ -O2 -Wall -I norn/plugin -I $MI norn/plugin/test/ref_compare.cc $MI/plaits/dsp/engine/waveshaping_engine.cc \
    $MI/plaits/dsp/engine/fm_engine.cc $MI/plaits/dsp/engine/grain_engine.cc \
    $MI/plaits/dsp/engine2/wave_terrain_engine.cc $MI/plaits/resources.cc $MI/stmlib/dsp/units.cc -o /tmp/norn_ref
/tmp/norn_ref && /tmp/norn_ref fm && /tmp/norn_ref gr && /tmp/norn_ref wt
```

FM has one known miss: a noisy setting (C2, harmonics 0.25, timbre 0.75, morph 0) whose band levels differ by about
1.6 dB, just outside the test's tolerance. Wave terrain's high notes (72 and up) fold harmonics back from far above
the sample rate, differently at Plaits' rate and the OP-1's, so they get a wider tolerance; `REF_SELF=1 /tmp/norn_ref
wt` compares Plaits with itself at the OP-1's rate, which differs by more than the port does.
`/tmp/norn_ref 60 0.75 0.5 0` (note, harmonics, timbre, morph; `fm`, `gr` or `wt` first for the other models) prints
one setting's spectrum.

The newer models compare the same way:

```bash
g++ -O2 -Wall -I norn/plugin -I $MI norn/plugin/test/ref_compare2.cc $MI/plaits/dsp/engine/noise_engine.cc     $MI/plaits/dsp/engine/virtual_analog_engine.cc $MI/plaits/dsp/engine2/phase_distortion_engine.cc     $MI/plaits/dsp/engine/bass_drum_engine.cc $MI/plaits/dsp/engine/modal_engine.cc     $MI/plaits/dsp/physical_modelling/modal_voice.cc $MI/plaits/dsp/physical_modelling/resonator.cc     $MI/plaits/resources.cc $MI/stmlib/dsp/units.cc     $MI/stmlib/utils/random.cc -o /tmp/norn_ref2
/tmp/norn_ref2 nz && /tmp/norn_ref2 va && /tmp/norn_ref2 pd && /tmp/norn_ref2 bd && /tmp/norn_ref2 md
```

Some settings are printed but not scored, with the reason: noise too sparse to measure, analog's unison and octave
beating (the two oscillators drift differently), and phase distortion's aliasing above Plaits' own rate.

Regenerate the tables with
`python norn/plugin/gen_tables.py <MI>/plaits/resources.cc`.

## License

The plugin is GPL-3.0-or-later with the OP-1 firmware permission (`plugin/LICENSE`, `plugin/NOTICE`). The Plaits code
and tables it is ported from are Emilie Gillet's, MIT; `plugin/NOTICE` carries that notice.
