# Norn

A synth engine for the original OP-1 running Hundekraft 3.3.2, built from the synthesis models of Mutable
Instruments' [Plaits](https://pichenettes.github.io/mutable-instruments-documentation/modules/plaits/manual/). Not a
Mutable Instruments product.

**Status: prototype 0.9.0 (needs our custom core, 3.3.2-vp13 or later; 0.5.2 runs on the official core).** 0.9.0 adds
Plaits' second output, AUX, for every model: push blue and pick `out` or `aux` (below; not yet on the device). Nine
models, chosen with blue: the waveshaper (31%), two-operator FM (24% of the CPU for six voices), the formant model
(25%), wave terrain (31%), and, not yet measured on the device, filtered noise, virtual analog, phase distortion,
the kick (Plaits' analog bass drum; all four new in 0.7.0) and, new in 0.8.0, modal (Plaits' modal resonator: 24
struck resonators, their inner loop hand-written in Blackfin assembly; about 30% by the simulator). The plugin is
about 145 KB (118 KB before AUX), most of it Plaits' wavetables for three of wave terrain's terrains. 0.5.0 adds the screen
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

**The output (blue's page 2).** Push blue: its readout changes from MODEL to OUTPUT, and turning it picks `out`
(Plaits' OUT, the sound above) or `aux` (Plaits' AUX, a second sound from the same note and knobs), one click each.
Push blue again to go back to the model; a small `aux` stays beside the model's name. The choice is saved with the
sound (preset word 5; sounds from before 0.9.0 play OUT) and LFOs can't reach it. Changing it during a note starts
that note again. The kick plays one note at a time on both outputs (below). To have both, as on Plaits, record the part twice, on two tape tracks (the manual has tips).

| Model | AUX | Knobs that change |
| --- | --- | --- |
| Waveshaper | The wave through a second fold, with a sine blended in as the fold comes down | None |
| FM | A sine an octave below, bent a little by the FM sound: a sub | None |
| Formant | Plaits' "Z" oscillator, a different formant voice | Green: mode (how the formant restarts with the note). Orange: contour (the shape of each cycle) |
| Wave terrain | A sine folded over the same terrain | None |
| Noise | The clocked noise through two band-passes | Green: interval of the second band, two octaves below to two above |
| Analog | Two synced oscillators, the second detuned by green, one taken from the other | White: sync, both sweeping up 4 octaves. Orange: shape (triangle, saw, square, narrowing pulse) |
| Phase | The same sound with its second oscillator running free of the note | None |
| Kick | Plaits' synthetic bass drum: cleaner, with a click and a puff of noise | Green: the pitch sweep, how far (left half) then how long (right half). White also sets the click |
| Modal | The strike alone, before the resonators | Green does nothing; white is its brightness, orange turns it down a little |

AUX keeps Plaits' own levels (its `aux_gain`), so it can be louder or quieter than OUT. Three AUX sounds (noise, analog
and the kick) are worked out at 44.1 kHz, close to Plaits' own 47.9 kHz, and doubled to the voices' 88.2 kHz by halfway
points, as modal's OUT is: at 88.2 kHz they cost 1.7 to 2.7 times a voice's budget. Each header says what differs from
Plaits.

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
| `plugin/norn_cap.h` | How many voices of each model may sound at once (the kick: one), and the cut of the oldest. |
| `plugin/test/cap_test.c` | Host test of the cap: never over it, the oldest goes first, a clean fade, then silence. |
| `plugin/test/aux_test.c` | The same safety test for every model's AUX, with the model and the output switched mid-note. |
| `plugin/test/md_asm_test.c`, `plugin/test/bfin_start.S` | Runs on a Blackfin simulator: modal's assembly against its C, bit for bit, and its cost. |
| `plugin/test/weave_test.c` | Host test of the weave against the mockup; writes SVG previews. |
| `plugin/test/ref_compare.cc` | Compares the port with Plaits' own engines by spectrum, 375 settings a model; `aux` first compares the AUX outputs. |
| `plugin/test/ref_compare2.cc` | The same for the newer models (noise, analog, phase, kick, modal), 500 settings each; `vso` compares one of analog AUX's oscillators alone. |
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
gcc -O2 -Wall -I norn/plugin norn/plugin/test/aux_test.c -lm -o /tmp/norn_aux && /tmp/norn_aux
gcc -O2 -Wall -I norn/plugin norn/plugin/test/cap_test.c -o /tmp/norn_cap && /tmp/norn_cap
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

The AUX outputs compare with `aux` as the first argument (the builds need `-DTEST` for stmlib on a PC):

```bash
/tmp/norn_ref aux && /tmp/norn_ref aux fm && /tmp/norn_ref aux gr && /tmp/norn_ref aux wt
/tmp/norn_ref2 aux nz && /tmp/norn_ref2 aux va && /tmp/norn_ref2 aux pd && /tmp/norn_ref2 aux bd && /tmp/norn_ref2 aux md
/tmp/norn_ref2 vso
```

All nine match, within these limits (each is explained where the test sets it):

1. **Waveshaper AUX** is held to -18 dB instead of -20 dB: its two worst settings (the fold at full on note 60) differ
   by -18.6 and -19.7 dB.
2. **FM AUX** with a strong index and feedback is compared by bands, as FM OUT's noisy settings are: the sub is bent by
   the carrier, so small line-by-line differences in the carrier grow (worst -16.2 dB by bands).
3. **Formant AUX** quieter than -20 dB (the formant held at its 12 kHz top) is allowed 1 dB of loudness, not 0.5 dB.
4. **Wave terrain AUX** on notes 72 and up is held to -9 dB and 2.5 dB (OUT: -10 dB and 1.5 dB): AUX folds the terrain
   once more, so the two rates alias more differently.
5. **Analog AUX** is the difference of two oscillators at related pitches, so its spectrum depends on their phases:
   the test starts them as Plaits' power-on does. Not scored: morph at the top (two pulses 0.5 % of a cycle wide,
   their cancelling set by phase to within that width), and an oscillator held at the top frequency (Plaits' own
   aliasing there). `vso` scores a single oscillator over the same knobs instead, and matches at all 500 settings.
6. **Noise AUX** is averaged over 16 runs, and the kick's AUX over 6 (both have random parts).

Cost on the Blackfin simulator, in packets a 128-sample voice block (about 31,000 is the 35 % rule for six voices; the
range is over still and moving knobs at two notes; the device decides):

| Model | OUT | AUX |
| --- | --- | --- |
| Waveshaper | 24,500 to 24,800 | 29,400 to 29,800 |
| FM | 14,500 to 19,000 | 19,400 to 22,700 |
| Formant | 21,100 to 22,000 | 12,500 to 17,700 |
| Wave terrain | 24,800 to 29,000 | 27,300 to 32,300 |
| Noise | 30,300 to 35,900 | 24,900 to 31,400 |
| Analog | 27,100 to 44,200 | 20,500 to 35,400 |
| Phase | 26,900 to 42,300 | 16,800 to 32,600 |
| Kick | 87,200 to 99,000 | 43,000 to 43,700 |
| Modal | 10,200 to 29,900 | 1,000 to 1,500 |

The kick is far over on both outputs, so it plays one voice at a time (`plugin/norn_cap.h`: a cap for each model, six
for the rest): a new hit cuts the one still ringing, which fades over its next block, and a cut voice costs nothing.
One kick is half the synth's share on OUT, a quarter on AUX. Analog, phase and noise OUT go over with knobs moving;
they keep six voices until the device says otherwise.

Regenerate the tables with
`python norn/plugin/gen_tables.py <MI>/plaits/resources.cc`.

## License

The plugin is GPL-3.0-or-later with the OP-1 firmware permission (`plugin/LICENSE`, `plugin/NOTICE`). The Plaits code
and tables it is ported from are Emilie Gillet's, MIT; `plugin/NOTICE` carries that notice.
