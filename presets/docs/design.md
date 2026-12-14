# Module presets: design draft (issue 19)

Save the settings of one part of a sound (the engine on T1, the effect on T3, the LFO on T4) under a name, and load
them into any other sound without touching the rest of it. Works for stock and custom engines, effects and LFOs.

The project is called Presets (decided 2026-12-03). First build: effect and LFO presets (T3, T4). Engine presets
(T1) come after.

Facts it rests on: `D:\src\op-1\my repos\OP1-r246\NOTES.md`, "List picker, mode 8" (traced 2026-12-03), and the device check of
Shift + T1 the same day.

## 1. How you use it

1. Press Shift + T1, T3 or T4 as now. The list of engines, effects or LFOs opens, and blue picks one, as now.
2. When the highlighted row has saved presets, a list appears on the right, as it does today for SAMPLER and DRUM in
   the T1 list. Its first entry is the type itself, then your presets by name.
3. Turn green to step through them. Each is applied as you pass it, the way blue already swaps the effect live.
4. To save: set up an engine, effect or LFO the way you like, press Shift + T1, T3 or T4, and push red. A letter grid
   opens with the type's name; type a name and push red. The new preset appears in the list.
5. White push on a preset renames it (the letter grid, with its name). Shift + white held through the clock deletes it;
   letting go cancels. On the type's own entry, both do nothing but show a toast.
6. Leave the list as now (the T key again, or a mode key). The sound keeps what you last picked, and saving the sound
   saves it, as with any other change.

| Control | In the T1, T3 or T4 list |
| --- | --- |
| Blue | Type (engine, effect, LFO), as now |
| Green | The type itself, then its presets |
| Red push | Save the current settings as a new preset |
| White push | Rename the highlighted preset |
| Shift + white, held | Delete the highlighted preset |

These match Hundekraft's naming feature in the sound preset browser (Shift + sound key): white push renames there too,
and Shift + white held deletes.

## 2. What a preset holds

1. **Effect (T3):** the effect's name and its 8 parameter words, raw, as the sound stores them. Custom effects are
   kept by plugin name, not by their place in the load order, so a preset still finds its effect after plugins are
   added or removed.
2. **LFO (T4):** the LFO's name and its 8 words. For an LFO whose settings live in the sound's record (matrix, the
   bridged Opus types: `op1_feature_lforec.h`, the words hold only the record's id), also the record's 64 values
   (core 3.3.2-vp20). A pick stores them as the slot's record under a new id and puts that id into the words, as the
   type's own page does after an edit. Before vp20 only the id was saved, which finds nothing later: those presets load
   the type's defaults.
3. **Engine (T1):** the engine's name, its 8 words, and, for a custom engine, its stored record and data blob
   (`op1_plugin.h`, the engine record and `OP1_ENGINE_DATA_MAX` data). Not the envelope, effect or LFO.
4. Nothing from the running sound: no delay buffer, no voice state.

A preset loads only onto the type it was saved from, since raw words mean different things on different types. The
same effect preset works on a synth or a drum sound.

## 3. How the lists get their green side

R246 builds each list once, as rows of 0x30 bytes, from op1.db (`SELECT id, type FROM fx_types`, `lfo_types`,
`synth_types`, `drum_types`). A row with its own id is picked directly. A row with id -1 is a folder: the picker then
returns the id of the child under green. R246 already makes SAMPLER (synth) and DRUM (drum) folders this way, with
`0x01A185F4`.

The core adds our children after R246 builds a list:

1. For each type that has presets, the row becomes a folder. Its first child is the type itself, with the type's
   stock id, so picking it does exactly what picking the row did before.
2. Then one child per preset, named as saved, with an id from our own range (section 4).
3. SAMPLER and DRUM keep their stock children. Our presets go in the same list, after the stock entries (to confirm).
4. After a save, rename or delete, the list is rebuilt in place, the way Hundekraft's preset tools rebuild the sound
   browser (on the KeyHandler thread, with the selection kept on the new entry or its neighbour).

## 4. Ids and loading

1. Stock ids: > 0 is a type id from the table; <= 0 is a saved sound or kit (minus its index), on the T1 SAMPLER and
   DRUM rows.
2. Ours: a range stock never uses, such as `0x40000000 + preset row id`.
3. On a pick with one of our ids, the core:
   1. picks the type as stock would (its stock id, through the stock path, so a custom effect still loads in the filter
      slot with its selector word);
   2. writes the preset's words over the slot's (and the engine's record and data), the way an encoder turn does
      (`PATCH_SET_FX` and its engine and LFO equivalents), so the sound saves them.
4. The jobs that load T1 picks are already wrapped by Hundekraft (`0x0193FFAC` synth, `0x0193F86C` drum).
5. **T3 and T4 hook point** (traced 2026-12-03, NOTES.md "What a pick does"). Every pick in the synth or drum list
   reaches one handler (synth `0x01A50F8C`, drum `0x01977F84`), which calls a setter with (id, slot), then hands the
   slot to the audio core:

   | | Setter call | Then (switches it on) |
   | --- | --- | --- |
   | Synth FX | `0x01A02ABA` at `0x01A50FC8` | `0x019672C8(slot, 1)` |
   | Synth LFO | `0x01A02B0A` at `0x01A50FE4` | `0x019672B8(slot, 1)` |
   | Drum FX | `0x01A02B32` at `0x01977FB4` | `0x019672A8(slot, 1)` |
   | Drum LFO | `0x01A02AE2` at `0x01977FCE` | `0x01967298(slot, 1)` |

   The setter does the whole pick: it writes the type and the table's **default** params into the slot's patch
   (synth `0x01DDD7E8 + slot * 0x38`, drum `0x01DDD9A8 + slot * 0x38`) and calls the patch's listener, which builds
   the new effect or LFO. The `0x019672xx` call after it only sets the slot's FX-on or LFO-on flag.
6. **The shim.** Repoint those four CALLs at one core function. For a stock id it calls the setter as before. For one
   of ours it:
   1. calls the setter with the preset's type id (the effect or LFO is built with its defaults, as a stock pick);
   2. writes the preset's 8 words into the slot's live words (`op1_fx_knobs`, the LFO's `lfo_words`), then
      `PATCH_SET_FX` (`0x019FF664`) or `PATCH_SET_LFO` (`0x019FF734`) with them. That is exactly what Hundekraft does
      after every encoder turn today, so it is heard at once and saved with the sound, with no second rebuild.
   For a moment the defaults may play (the audio blocks between the two steps; which thread runs the pick handler
   is not confirmed); if that is ever audible, the shim can write the words into the JSON before the setter's listener runs instead.

## 5. Where presets are stored

One new table in op1.db, next to the stock ones, which stock firmware never reads:

| Column | |
| --- | --- |
| `id` | integer primary key |
| `module` | `engine`, `fx` or `lfo` |
| `type` | the type's name (`delay`, `khorus`, `fm`, ...) |
| `name` | the preset's name, `[a-z0-9 _-]`, up to 12 characters (as sound names) |
| `words` | the 8 words |
| `rec` | an LFO's record values, comma-separated, trailing zeros left off (vp20; added by `ALTER TABLE` to an older table) |
| `data` | engine record and data, when there are any (planned) |

Rename and delete are one statement each. Presets survive a reboot and a core upgrade. Deleted presets could go to a
second table for undo, as Hundekraft keeps the last 16 deleted sounds.

## 6. LFO targets

Some LFOs point at a parameter of the engine (the stock element LFO's destination, for one). A preset saved on one
engine may point at something another engine doesn't have.

Proposed: on load, keep every word, but if the target isn't valid for the slot's engine, set the target to the
LFO's default and show a toast ("target not here"). Not decided yet; which LFO words are targets has to be read per
LFO type first.

## 7. Core additions

This is core work (kennel), plus a small feature file for the controls:

1. Building the children: a hook after the type-list builders (`0x019707D8` for FX and LFO, `0x01A02440` synth,
   `0x01A025E8` drum).
2. Loading: the pick hooks in section 4.
3. The red, white and Shift + white pushes in mode 8 for the T1, T3 and T4 lists. Stock passes all four encoder pushes
   on in mode 8 (key handler `0x01A16F8C`), and Hundekraft's naming feature only takes them in the sound browsers.
4. The table, and saving, renaming and deleting from it on the main loop.
5. Possibly an `op1_*` call so a custom engine, effect or LFO can say which of its words are not part of a preset
   (none need it today).

## 8. Open questions

1. Order on SAMPLER and DRUM: our presets after the stock sounds and kits, or before?
2. The master effect (Shift + mixer, then T3): give it presets too? Its list comes from the same `fx_types` builder.
3. LFO targets (section 6).
4. One small R246 puzzle: by our reading a row with its own type id never opens its children, yet SAMPLER does. Either
   SAMPLER's row has no type id, or the picker is read wrong. To settle while building section 3.
5. Envelope (T2) presets: not asked for; the same scheme would fit if wanted later.
