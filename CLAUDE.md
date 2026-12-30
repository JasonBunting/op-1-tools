# op-1-tools

Plugins and companion apps for the original OP-1 running Hundekraft. See README.md for what each project is.

## Layout: one folder per project

The repository is organized by project, so anyone can take one piece without the rest. Keep it that way:

1. Anything about one project goes in that project's folder:
   1. `mirror/`: `plugin/`, `windows/`, `mobile/`, `manual/`, `docs/`, `release.sh`, `README.md`, `HARDWARE-TEST.md`
   2. `patternplus/`: `plugin/`, `manual/`, `docs/`, `HARDWARE-TEST.md`, `README.md`
   3. `bragi/` (was `mouth/`): `plugin/` (with `gen_tables.py`, `presets.py` and `test/`), `presets/`, `manual/`, `README.md`, `HARDWARE-TEST.md`
   4. `ratatoskr/`: `plugin/` (with `test/`), `manual/`, `README.md`, `HARDWARE-TEST.md`
   5. `norn/`: `plugin/` (with `gen_tables.py` and `test/`), `manual/`, `docs/`, `design/`, `README.md`, `HARDWARE-TEST.md`
   6. `kari/` (was `rotor147/`): `plugin/` (with `rc_dsp.h` and `test/`), `manual/`, `README.md`, `HARDWARE-TEST.md`
   7. `bifrost/`: `plugin/` (with `test/`), `manual/`, `README.md`, `HARDWARE-TEST.md`
   8. `hamr/`: `plugin/` (with `gen_tables.py` and `test/`), `docs/`, `README.md`, `HARDWARE-TEST.md`
   9. `boundless/`: `plugin/` (with `test/`), `README.md`, `HARDWARE-TEST.md`
   10. `sleipnir/`: `plugin/` (with `test/`), `manual/`, `README.md`, `HARDWARE-TEST.md`
   11. `loptr/`: `plugin/` (with `test/`), `README.md`
   12. `presets/`: `manual/`, `docs/`, `README.md`, `HARDWARE-TEST.md` (its code is in the custom core)
   13. `research/<tool>/`: throwaway probes, such as `rastprobe/` (`plugin/`, `listener/`)
2. Only shared things live at the root: `README.md` (an index of the projects), `LICENSE`, `CLAUDE.md`, `.env.example`,
   `op-1-tools.slnx`, `tools/` (scripts every project uses), and `index.html` with `.nojekyll` (the GitHub Pages front
   page, linking each project's manual: add a row for a new manual). Don't create root-level `docs/`, `firmware/`,
   `desktop/` or `mobile/` folders, or loose notes at the root.
3. A new plugin or project gets a new top-level folder with the same shape:
   1. `<name>/plugin/` with `plugin.json`, `LICENSE`, `NOTICE` (GPL-3.0-or-later with the OP-1 firmware permission,
      as in the existing plugins), and `test/` for host tests;
   2. `<name>/README.md`;
   3. a row in the root README's project table.
   `tools/build.sh` finds `*/plugin/` and `research/*/plugin/` folders on its own.
4. List new docs in the owning project's README table. Each plugin project has an HTML manual in `<project>/manual/`
   (Pattern+'s is the model: its own copy of `manual.css`, `keys/`, and `img/` for screenshots); keep it in step with
   the controls when they change.
5. Personal files (device backups, videos, downloads, the Hundekraft source) stay outside the repository.
6. Never commit EPUB files (`.gitignore` skips them), and don't generate one unless asked. The Markdown, such as
   `HARDWARE-TEST.md`, is the only copy to keep up to date.

## Designing controls: think about LFOs

Today the OP-1's LFOs (and MIDI CCs) automate only the four page-1 knobs of a synth engine or effect. Page 2 (preset
words 5-7 for blue, green, white; orange's page 2 in the engine record, as Ratatoskr keeps it) isn't automated yet; we
own the core, so page-2 targets can be added (Quad's 5-bit target field uses 0..30). Hundekraft's Quad LFO matters
most: four LFOs per sound, per-voice modes (GATE restarts per note, SHOT one cycle, RAND a held random value per note,
VOIC per-voice phase), chaos waves, and LFOs that modulate each other; Pond is four chaotic ones. Design with them in
mind: a per-voice LFO can give every voice of a chord a different value. Automation is a big part of playing, so for
every plugin:

1. Put the controls worth moving over time (timbre, shape, position, depth) on page 1. Page 2, the settings page and
   orange's page 2 are for set-and-forget choices (modes, ranges, sync, which word or pattern).
2. Make page-1 knobs safe and musical across their whole range at LFO speed: no clicks, no stuck states, no jumps
   between steps unless the steps are the point.
3. When a new control is proposed, say how an LFO on it would sound, and whether that is a reason to move it.
4. Orange can have a page 2 now (the engine record, `op1_engine_data`); designs from before that may have room to
   rebalance.

## Build

1. `tools/build.sh [project...]` packs plugins into `build/<id>.knl`, from Git Bash or WSL. It reads
   `HUNDEKRAFT_KENNEL` (the WSL path of the Hundekraft source's `ext/kennel`) from `.env`, which Git ignores; see
   `.env.example`.
2. `dotnet build op-1-tools.slnx` builds every C# project.
3. Each project's README has its host tests and, where there is one, its release steps. Release tags are per
   project: `mirror-v<version>`, `patternplus-v<version>`, `bragi-v<version>` (Mouth's releases were `mouth-v<version>`).
4. `python tools/compile_commands.py` writes `compile_commands.json` (Git ignores it) for clangd: every plugin's C
   sources and host tests, against the SDK in `.env`. Run it again after adding a plugin, a source file or a test.

## Hundekraft core

Every plugin, doc, build path and release script follows the core installed on the OP-1 (3.3.2 at the time of
writing). On a core upgrade, rebuild every plugin and update every reference in one pass. The official plugin guide is
https://hundekraft.github.io/op1-workshop/llms.txt.

## Original OP-1 performance

Target the ADSP-BF524 with this repo's toolchain and plugin SDK.
Check the actual callback rate and block size for the code you touch.
Preserve sound, timing, and supported polyphony unless we agree to a tradeoff.

- Do work at the lowest rate that preserves behavior. Compute coefficients
  when parameters change, move block constants outside sample loops, and
  smooth updates where needed. Keep allocation, logging, and I/O out of
  the audio callback. Redraw UI only when it changes.
- Reuse the SDK's fixed-point, saturation, and lookup helpers. Favor
  fixed-point in hot DSP loops. Document scaling and accumulator headroom.
  Check generated code for software float, division, and wide-arithmetic
  helper calls before assuming a loop is cheap.
- Keep hot loops simple and buffers contiguous and aligned. Check whether
  the compiler emits hardware loops and multiply-accumulate instructions.
  Use SDK-managed L1 for measured hotspots where the budget allows.
  Compare code size and cycles before keeping inlining, loop unrolling,
  larger tables, or assembly.
- For performance changes, report before/after peak audio-block time or
  load, packaged plugin bytes, and any material RAM change. Use the same
  patch and workload on both builds, including max voices, release tails,
  and tape/FX when relevant. Label simulator results separately from
  measurements on the device.
- Apply the DSP guidance to on-device audio code in plugins such as Norn and 
  Ratatoskr. For sequencers and USB MIDI code such as Pattern Plus and 
  Bifrost, focus on callback timing, bounded work, and code size. When a 
  plugin has a measured CPU or voice budget, document it alongside that 
  plugin. For fixed-point changes that can affect sound, compare the audio 
  before and after.