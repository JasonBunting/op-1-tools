# Presets

Save an effect's or an LFO's settings under a name, and load them into any other synth or drum sound, without
touching the rest of the sound. Works for stock effects and LFOs and for plugin ones.

It's part of our local Hundekraft core (3.3.2-vp6 and later), not a plugin file: the code is `kennel/kn_modpre.c` on
the `custom` branch in `D:\src\op-1\my repos\hundekraft-vpitch`.

## How to use it

| Control | In the Shift + T3 (effect) or Shift + T4 (LFO) list |
| --- | --- |
| Blue | Pick the effect or LFO, as always |
| Green | **default**, then that type's saved presets; each is applied as you reach it |
| Red push | Save the current effect or LFO as a preset (name it with the letter grid; a taken name is overwritten) |
| White push | Rename the highlighted preset |
| Shift + white, held | Delete the highlighted preset (let go before the clock runs out to cancel) |

Presets are kept in the OP-1's own database, so they survive restarts. The master effect (mixer, Shift + T3) has no
presets yet.

## Files

| File | What |
| --- | --- |
| [manual/manual.html](manual/manual.html) | The manual |
| [docs/design.md](docs/design.md) | The design and the firmware facts it rests on |
| [HARDWARE-TEST.md](HARDWARE-TEST.md) | Device test steps |
