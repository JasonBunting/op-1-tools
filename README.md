# op-1-tools

Plugins and companion apps for the original OP-1 running [Hundekraft](https://hundekraft.github.io/op1-workshop/).

**Manuals and downloads: https://jasonbunting.github.io/op-1-tools/**

| Project | What it is | Status | Get it |
| --- | --- | --- | --- |
| [OP-1 Mirror](mirror/README.md) | Shows the OP-1's screen live on Windows or an Android phone: a plugin plus two viewer apps | Works, v1.2.3 | [Releases](https://github.com/JasonBunting/op-1-tools/releases) |
| [Pattern+](patternplus/README.md) | A sequencer plugin like stock Pattern, plus pages, chains and saving | In progress, 0.8.4 | [Build from source](patternplus/README.md) |
| [Boundless](boundless/README.md) | One endless grid sequencer that scrolls right, built from Pattern+: no pages, no chains, only the grid | Proof of concept, 0.3.1 | [Build from source](boundless/README.md) |
| [Bragi](bragi/README.md) | The poet (was Mouth): a singing, babbling voice synth: vowels, voices from bass to soprano, and made-up words | In progress, 0.7.0 | [Build from source](bragi/README.md) |
| [Ratatoskr](ratatoskr/README.md) | Grains from the sampler's recording around a squirrel playhead that holds, travels, bounces, wanders or jumps up a tree | In progress, 0.3.9 | [Build from source](ratatoskr/README.md) |
| [Norn](norn/README.md) | Synthesis models from Mutable Instruments' Plaits; twenty of its 24, from the waveshaper and FM to drums and a chiptune voice | Prototype, 0.12.0 (needs our custom core, 3.3.2-vp13; 0.5.2 runs on the official core) | [Build from source](norn/README.md) |
| [Kári](kari/README.md) (was rotor147) | A rotary speaker effect: horn and bass rotors with their own inertia, drive, near or far mics | Prototype, 0.5.4 | [Build from source](kari/README.md) |
| [Loptr](loptr/README.md) | A phaser and flanger effect: 4- or 8-stage phaser or a flanger, bipolar feedback, a stereo spread on the master | Prototype, 0.4.0 | [Build from source](loptr/README.md) |
| [Bifrost](bifrost/README.md) | Plug a USB MIDI keyboard straight into the OP-1 through an OTG adapter and play it, no computer needed | Prototype, 0.4.1 | [Build from source](bifrost/README.md) |
| [Hamr](hamr/README.md) | Blends two of your saved sampler sounds into one shapeshifting voice, morphing between them live | Prototype, 0.1.0 (needs our local core) | [Build from source](hamr/README.md) |
| [Sleipnir](sleipnir/README.md) | Shortcuts: hold Shift and a key, tap another. Three-key chords, set on the clock screen's T2 page or in a text file, that change any plugin's settings | Prototype, 0.3.1, awaiting device test (needs our custom core, 3.3.2-vp15; not published, ask in an issue) | [Manual](sleipnir/manual/manual.html) |
| [Presets](presets/README.md) | Save an effect's or LFO's settings under a name and load them into any sound, from the Shift + T3 / T4 lists | Prototype (in our custom core, 3.3.2-vp6; not published, ask in an issue) | [Manual](presets/manual/manual.html) |

Shared as-is, in the hope it helps. It is a personal project and not actively supported: issues and pull requests
may sit unanswered, so fork freely.

## Requirements

1. An original OP-1 running Hundekraft 3.3. The mirror plugin also runs on 3.1.4 and 3.2.3.
2. To build from source:
   1. the .NET 8 SDK or later, for the mirror's viewers (the Android one also needs .NET 10 and the MAUI workload);
   2. for the plugins, WSL (Ubuntu 24.04) with a `bfin-elf` toolchain and the Hundekraft 3.3.2 source (for its SDK
      headers and packer).

## Layout

Each project is a folder of its own, so you can take just the piece you want:

| Path | What |
| --- | --- |
| `mirror/` | OP-1 Mirror: `plugin/` (the OP-1 side), `windows/` and `mobile/` viewers, `manual/`, `docs/`, `release.sh`. |
| `patternplus/` | Pattern+: `plugin/`, `manual/`, `docs/`, and `HARDWARE-TEST.md`, the controls and device tests. |
| `boundless/` | Boundless: `plugin/` (grid, playback, saving, host test), `HARDWARE-TEST.md`. |
| `bragi/` | Bragi (was Mouth): `plugin/` (engine, formant table, preset generator, host test), `presets/`, `manual/`, `HARDWARE-TEST.md`. |
| `ratatoskr/` | Ratatoskr: `plugin/` (engine, screen, host test), `manual/`, `HARDWARE-TEST.md`. |
| `norn/` | Norn: `plugin/` (engine, ported Plaits models, host test, comparison with Plaits), `manual/`, `design/`, `HARDWARE-TEST.md`. |
| `kari/` | Kári: `plugin/` (DSP, adapter, host test and renders), `manual/`, `HARDWARE-TEST.md`. |
| `loptr/` | Loptr: `plugin/` (DSP, tables and their generator, adapter and plain screen, host test and renders). |
| `bifrost/` | Bifrost: `plugin/` (the feature, the USB host code, host test), `manual/`, `HARDWARE-TEST.md`. |
| `hamr/` | Hamr: `plugin/` (engine, DSP, tables, host test), `docs/`, `HARDWARE-TEST.md`. |
| `sleipnir/` | Sleipnir (shortcuts): `plugin/` (input filter, chord logic, the file, the T2 editor, host test), `manual/`, `HARDWARE-TEST.md`. |
| `presets/` | Presets: `manual/`, `docs/` (design), `HARDWARE-TEST.md`. The code is in our local core (`kennel/kn_modpre.c`). |
| `research/` | Throwaway probes; see [Research tools](#research-tools). |
| `tools/` | Shared scripts: the toolchain build, the plugin packer and `build.sh`. |
| `op-1-tools.slnx` | Every C# project, for Visual Studio or `dotnet build`. |
| `CLAUDE.md` | Layout and build rules for AI coding assistants (and a handy summary for people). |

A plugin always lives in `<project>/plugin/`, with its `plugin.json`, LICENSE and NOTICE, and a `test/` folder for
host tests. A new project gets a top-level folder with the same shape and its own README, and `tools/build.sh` finds
it with no changes.

## Build

Once:

1. In WSL, build the `bfin-elf` toolchain into `~/bfin`:
   ```bash
   tr -d '\r' < tools/build-bfin-toolchain.sh > /tmp/build-bfin.sh && bash /tmp/build-bfin.sh
   ```
2. Copy `.env.example` to `.env` (Git ignores it) and set `HUNDEKRAFT_KENNEL` to the WSL path of the Hundekraft
   source's `ext/kennel`.

Then, from the repository root, in Git Bash or WSL:

```bash
tools/build.sh
```

That packs every plugin into `build/<id>.knl`. Name projects to pack only those, as in `tools/build.sh patternplus`.

For the C# projects:

```bash
dotnet build op-1-tools.slnx
```

Each project's README covers running, testing and releasing it.

## License

1. **The plugins** (every `plugin/` folder, and so their `.knl` files): GPL-3.0-or-later with the OP-1 firmware
   permission, the same terms as the Hundekraft SDK they are built with. See each folder's LICENSE and NOTICE, for
   example [the mirror's](mirror/plugin/LICENSE).
2. **Everything else** (the viewers, tools and docs): MIT, see [LICENSE](LICENSE).

No Teenage Engineering firmware or device data is included in this repository or needed beyond what is already on
your OP-1.

## Research tools

`research/usbhost/` (notes) and `research/usbprobe/` (a probe engine with a status screen) found how the OP-1 can be a
USB host; [Bifrost](bifrost/README.md) is the result. usbprobe stays as a diagnostic for keyboards that misbehave.

`research/rastprobe/` is a throwaway probe (a plugin and a Windows listener), built against the Hundekraft 3.1.4
SDK, that was used to find the OP-1's framebuffer for the mirror. It isn't meant for everyday use.

`research/tractprobe/` is a throwaway synth engine that measures how big a physically modelled vocal tract the OP-1
can run, as groundwork for a vocal synth. See [its README](research/tractprobe/README.md).

`research/pushprobe/` is a throwaway synth engine that counts the knob pushes the OP-1 reports, to tell a bouncing
knob switch from a firmware problem. See [its README](research/pushprobe/README.md).

`research/pushguard/` is a prototype of a fix for knob pushes that register twice: Hundekraft's trigger guard extended to
the four knob pushes. See [its README](research/pushguard/README.md).

`research/op1inventory/` is a page that lists the plugins installed on the OP-1 and can switch them off, using the workshop's own
USB MIDI code. See [its README](research/op1inventory/README.md).

`research/soundprobe/` is a throwaway feature plugin that copies a whole synth sound and puts it back, for Pattern+'s
sound recall idea (issue 5). See [its README](research/soundprobe/README.md).

`research/dbcopy/` is a throwaway feature plugin that copies the OP-1's databases (`op1_factory.db`, `op1.db`) to
`plugins/dbcopy/` on the USB disk at each boot, to read them on a computer. It found that a sequencer picked from the list
showed the old one's screen until an encoder moved (fixed in local core 3.3.2-vp16). Needs local core vp15 or later.

`research/r3-147/` holds [Kári](kari/README.md)'s design brief (written when it was rotor147) and screen mockups. See
[its README](research/r3-147/README.md).

`research/vpitch/` holds the design of a chord-glide plug-in (issue 14) and the device test of the per-voice pitch
hook it needs in a patched Hundekraft core. See [GLIDE-DESIGN.md](research/vpitch/GLIDE-DESIGN.md).

## AI assistance

This work would not have been undertaken without Claude and GPT-based AI assistance. Could it be done? Likely, but not as quickly and not as likely - personally, I've been programming computers for way too long to be excited enough to do these types of large projects in my spare time any longer. As much as I love writing code, I find other things more interesting now, such as playing with synthesizers and programming sequencers. AI-assisted software development makes sense, just as using code generation template assisted programming did back when systems like Ruby on Rails made it more common. The idea that template-based coding would stop there lacks extrapolating the available data. If you have philosophical differences with using this type of software.... don't. No one is forcing you to use it. Enjoy your stock OP-1 and forget you saw this. :P Thank you!
