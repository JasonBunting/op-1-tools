# Norn

A synth engine for the original OP-1 running Hundekraft 3.3.2, built from the synthesis models of Mutable
Instruments' [Plaits](https://pichenettes.github.io/mutable-instruments-documentation/modules/plaits/manual/). Not a
Mutable Instruments product.

**Status: prototype 0.13.0 (needs our custom core, 3.3.2-vp13 or later; 0.5.2 runs on the official core).** 0.13.0
adds speech and the six-operator FM engine with its three banks (FM BASS, FM KEYS, FM PADS): all 24 of Plaits'
models (`plugin/sp_dsp.h`, `plugin/dx_dsp.h`). About 315 KB (37 KB the spoken words, 25 KB the FM patches), 134 KB of
RAM. 0.12.0
added string and the string machine (ENSEMBLE on the screen; twenty of Plaits' 24; `plugin/st_dsp.h`,
`plugin/sm_dsp.h`): about 234 KB, 132 KB of RAM (31 KB the strings' delay memory, 25 KB the ensemble's chorus).
0.11.0 added chords and swarm (eighteen of Plaits' 24; `plugin/ch_dsp.h`, `plugin/sw_dsp.h`): about 221 KB, 74 KB of RAM
(15 KB of it the chords' wave blends). 0.10.2
put back the treble that half-rate models lose (`plugin/nr_lift.h`, below). 0.10.0
added seven models (harmonic, wavetable, particle, snare, hi-hat, filter, chip: sixteen of Plaits' 24) and a new model
display, a grid of three rows of eight in Plaits' own order; none of that has been on the device. 0.9.0 added Plaits'
second output, AUX, for every model: push blue and pick `out` or `aux` (below). Device CPU for six voices is known for
four models only: the waveshaper (31%), two-operator FM (24%), the formant model (25%) and wave terrain (31%); the
rest have simulator figures (below). Two inner loops beside modal's are hand-written in Blackfin assembly (harmonic's
oscillators, particle's filters). The plugin is about 202 KB (145 KB at 0.9.0) and takes about 60 KB of RAM (11 KB at
0.9.0), 49 KB of it particle's diffuser memory. 0.5.0 added the screen ("Three Keepers",
`design/Claude-UI-Handoff.md`) with Astra's three keepers (0.5.2).

The [manual](manual/manual.html) covers playing it; this README is the short version, plus building and testing.

## Controls

Blue chooses the **model**, one per click, in Plaits' own order, which is also the screen's grid (three rows of
eight, one cell for each of Plaits' 24 models): ANALOG, SHAPER, 2-OP FM, FORMANT, HARMONIC, WAVETABLE, CHORDS,
SPEECH; SWARM, NOISE, PARTICLE, STRING, MODAL, KICK, SNARE, HI-HAT; FILTER, PHASE, FM BASS, FM KEYS, FM PADS,
TERRAIN, ENSEMBLE, CHIP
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

The seven added in 0.10.0 (each model's header says more):

| Model | Green | White | Orange |
| --- | --- | --- | --- |
| Harmonic | `bumps`: how many peaks the window over the 24 harmonics has | `centre`: which harmonic is loudest | `width`: broad peaks (left) to narrow (right) |
| Wavetable | `bank`: one of four banks of 8 x 8 waves | `row` in the bank | `column` in the bank |
| Particle | `spread`: how far grains are thrown from the note | `density`: grains a second | `ring`: resonance (right of centre) or a diffuser (left) |
| Snare | `snappy`: drum (left) to noise (right) | `tone`: which of the drum's modes | `decay` |
| Hi-hat | `noise`: metallic (left) to noise (right) | `tone`: dark to bright | `decay`: closed to open |
| Filter | `character`: 24 dB resonant (left), no resonance (centre), 12 dB resonant (right) | `cutoff`: 2 octaves below the note to 8 above | `shape`: saw and square mixes |
| Chip | `chord`: one of 11, read at note-on | `arp`: one of 12 patterns, read at note-on | `shape`: the square's width |

Chip is Plaits' arpeggio behaviour with a key press as the trigger, and one arpeggiator shared by all voices, as the
module has one; its other behaviour (a chord's notes at once) is not built.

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
| `plugin/norn_models.h` | Blue's model ids and names, and the grid: Plaits' 24 models in its order, which is blue's walk. |
| `plugin/test/models_test.c` | Host test of the ids and order: valid for the core, the grid's built cells in order. |
| `plugin/test/models2_test.c` | Host test of the newer models for safety: every note and knob corner, jumps, retriggers, the kick dying away, modal's long ring and its headroom under fast strikes. |
| `plugin/hm_dsp.h`, `plugin/hm_harm.S` | Harmonic (Plaits' additive engine) in integers; its oscillator loop in Blackfin assembly, the same bits as the C. |
| `plugin/wv_dsp.h` | Wavetable in integers; reads wave terrain's wave data. |
| `plugin/pt_dsp.h`, `plugin/pt_ring.S` | Particle noise in integers; its filters in Blackfin assembly. The diffuser's memory (8 KB a voice) is in `norn.c`. |
| `plugin/sd_dsp.h`, `plugin/sd_tables.h`, `plugin/gen_sd.py` | The snare (analog on OUT, synthetic on AUX) in integers; its resonators are modal's. |
| `plugin/hh_dsp.h` | The hi-hat in integers, worked out at Plaits' own rate. |
| `plugin/ch_dsp.h` | Chords (Plaits' chord engine) in integers: a divide-down organ and wavetable notes; reads wave terrain's wave data. |
| `plugin/sw_dsp.h` | Swarm in integers: eight saws (OUT) or sines (AUX) with their grain envelopes. |
| `plugin/st_dsp.h`, `plugin/st_tables.h`, `plugin/gen_st.py` | The inharmonic string in integers, one string a voice, worked out at 44.1 kHz; its delay memory (5 KB a voice) is in `norn.c`. |
| `plugin/sp_dsp.h`, `plugin/sp_tables.h`, `plugin/gen_sp.py` | Speech in integers at 44.1 kHz: the formant voice (on modal's resonators), SAM, and the LPC voice with its five word banks, decoded when the tables are made. |
| `plugin/dx_dsp.h`, `plugin/dx_tables.h`, `plugin/gen_dx.py` | The six-operator FM engine in integers, one operator a pass, and Plaits' 96 patches; three models, one a bank. The key up reaches it (`dx_voice_off`) for a patch's release. |
| `plugin/sm_dsp.h`, `plugin/gen_sm.py` | The string machine in integers: chords' oscillators (`ch_dsp.h`), Plaits' filter and ensemble chorus; the chorus memory (4 KB a voice) is in `norn.c`. |
| `plugin/vf_dsp.h`, `plugin/vf_tables.h`, `plugin/gen_vf.py` | Filter (Plaits' virtual analog with filter) in integers, at half rate. |
| `plugin/ct_dsp.h`, `plugin/ct_tables.h`, `plugin/gen_ct.py` | Chip (Plaits' chiptune engine) in integers, and its chords. |
| `plugin/test/{hm,wv,pt,sd,hh,vf,ct}_test.c` | Host safety test of each of those, both outputs: every note and knob corner, jumps, retriggers. |
| `plugin/test/{hm,wv,pt,sd,hh,vf,ct}_ref.cc` | Each compared with Plaits' own engine; the build line is in each file's header. |
| `plugin/test/hm_asm_test.c`, `plugin/test/pt_asm_test.c` | The assembly loops against their C, on the Blackfin simulator. |
| `plugin/nr_lift.h` | The treble lift for the models worked out at half rate. |
| `plugin/norn_cap.h` | How many voices of each model may sound at once (the kick: one; the snare: four), and the cut of the oldest. |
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
for m in hm wv pt sd hh vf ct; do gcc -O2 -Wall -I norn/plugin norn/plugin/test/${m}_test.c -lm -o /tmp/norn_$m && /tmp/norn_$m; done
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

The comparison with Plaits needs the Mutable Instruments source (`MI`, here a WSL path). `-DTEST` makes
stmlib build on a PC, without its ARM instructions:

```bash
MI="/mnt/d/src/github/music production/eurorack"
g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/ref_compare.cc "$MI"/plaits/dsp/engine/waveshaping_engine.cc \
    "$MI"/plaits/dsp/engine/fm_engine.cc "$MI"/plaits/dsp/engine/grain_engine.cc \
    "$MI"/plaits/dsp/engine2/wave_terrain_engine.cc "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc -o /tmp/norn_ref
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
g++ -O2 -Wall -DTEST -I norn/plugin -I "$MI" norn/plugin/test/ref_compare2.cc "$MI"/plaits/dsp/engine/noise_engine.cc     "$MI"/plaits/dsp/engine/virtual_analog_engine.cc "$MI"/plaits/dsp/engine2/phase_distortion_engine.cc     "$MI"/plaits/dsp/engine/bass_drum_engine.cc "$MI"/plaits/dsp/engine/modal_engine.cc     "$MI"/plaits/dsp/physical_modelling/modal_voice.cc "$MI"/plaits/dsp/physical_modelling/resonator.cc     "$MI"/plaits/resources.cc "$MI"/stmlib/dsp/units.cc     "$MI"/stmlib/utils/random.cc -o /tmp/norn_ref2
/tmp/norn_ref2 nz && /tmp/norn_ref2 va && /tmp/norn_ref2 pd && /tmp/norn_ref2 bd && /tmp/norn_ref2 md
```

Some settings are printed but not scored, with the reason: noise too sparse to measure, analog's unison and octave
beating (the two oscillators drift differently), and phase distortion's aliasing above Plaits' own rate.

The AUX outputs compare with `aux` as the first argument:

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
| Harmonic | 16,700 to 24,800 | 12,600 to 14,900 |
| Wavetable | 10,800 to 22,000 | 18,500 to 27,700 |
| Particle | 19,700 to 30,600 | 7,300 to 8,400 |
| Snare | 29,400 to 38,600 | 26,700 to 26,800 |
| Hi-hat | 19,300 to 20,300 | 25,100 to 26,100 |
| Filter | 21,400 to 27,400 | 14,600 to 18,800 |
| Chip | 7,900 to 13,500 | 8,500 to 13,600 |
| Chords | 17,000 to 37,200 | 7,300 to 12,600 |
| Swarm | 21,800 to 32,900 | 25,100 to 27,300 |
| String | 16,000 to 25,700 | 3,000 |
| String machine | 27,300 to 43,400 | 27,300 to 43,400 |
| Speech | 12,200 to 29,600 | 9,300 to 22,400 |
| Six-op FM (each bank) | 23,100 to 24,500 | as OUT |

The kick is far over on both outputs, so it plays one voice at a time (`plugin/norn_cap.h`: a cap for each model, six
for the rest): a new hit cuts the one still ringing, which fades over its next block, and a cut voice costs nothing.
One kick is half the synth's share on OUT, a quarter on AUX. Analog, phase and noise OUT go over with knobs moving;
they keep six voices until the device says otherwise.

The snare's OUT is over with its upper modes on (tone in the right third) or knobs moving, so it plays four voices.
Chords' OUT is under with its knobs still (17,000 to 28,000) and over while orange moves (the wave being reblended:
37,200 at low notes), so it plays five. Swarm's OUT is over only from about C8 up (to 41,600 at the very top); it
keeps six. The string machine is under only up to middle C with its knobs still (27,300 to 28,700), 34,000 at C6
and 43,400 at C7 with every knob moving, so it plays four. String fits six (a note's first block costs about 4,000
more). Speech's worst case (the SAM and LPC voices crossing, a high note, white fully right) is 95 % of a share;
six-operator FM is under at every patch tried. Both (0.13.0) were sanity-checked on 24 to 37 settings: speech
matched on 23 of 24 on each output, FM on all 37 within 30 dB of the loudest band (below that Norn is quieter
between partials, supposed to be Plaits' aliasing at its lower rate). Both (0.12.0) were sanity-checked on 24 to 30 settings: the string machine matched on all; the string is
about 4 dB low around 2 kHz at one stiff setting (note 72), untraced, and with orange in its top 6 % a held note
swells about 0.5 dB a second (Plaits' does too, by a quarter of that). Chords and swarm (0.11.0) were sanity-checked against Plaits on a few dozen settings each, not swept:
`test/ch_ref.cc` and `test/sw_ref.cc` hold the comparisons; swarm's AUX is 3 to 15 dB low in one band 35 dB or more
under the note at one setting, untraced.
Particle's worst case is 99 % of a voice's share. The seven models of 0.10.0 against Plaits (each `_ref.cc` prints
its own limits):

1. **Harmonic, wavetable, filter, chip, hi-hat:** all settings scored match on both outputs. Not scored: settings
   where Plaits' 48 kHz rate aliases and 88.2 kHz does not (chip above 6 kHz, filter ringing above 7.35 kHz at full
   resonance, wavetable bands that are mostly Plaits' fold-back).
2. **Snare:** OUT matches at all 500 settings; AUX at 492, the other eight (note 72, timbre at full) missing a
   sideband 22 dB under the fundamental. OUT is brighter than Plaits above 12 kHz (+3 dB at 16 kHz): its noise is
   white to 44.1 kHz here.
3. **Particle:** random, so compared by long averages: 338 of 500 OUT settings match, 160 are too sparse to score
   (one or two clicks a second), and 2 fail in one low band each (one by chance, one about 3 dB high).
4. **Half rate:** modal OUT, filter (both outputs), noise and analog AUX, particle OUT and the kick's and snare's AUX
   drums are worked out at 44.1 kHz and brought up by halfway points, which lose treble (-1.1 dB at 10 kHz, -3 dB at
   16 kHz). Since 0.10.2 `plugin/nr_lift.h` puts it back on the first five (within about 0.5 dB up to 16 kHz, for
   about 1,500 packets a voice block); by ear the difference was clear on one and slight on the rest. Particle and
   the two drums are left alone: next to nothing up there.

Regenerate the tables with
`python norn/plugin/gen_tables.py <MI>/plaits/resources.cc`.

## License

The plugin is GPL-3.0-or-later with the OP-1 firmware permission (`plugin/LICENSE`, `plugin/NOTICE`). The Plaits code
and tables it is ported from are Emilie Gillet's, MIT; `plugin/NOTICE` carries that notice.
