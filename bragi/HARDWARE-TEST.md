# Bragi: hardware test

Every step says what to do, then what you should see or hear. If what happens is different, write down the step
number and what happened, and keep going unless the OP-1 froze. At the end there's a short list of things to report.

Bragi is Mouth with a new name (0.6.0). Section 1 checks that it picks up where Mouth left off, so do it first, while
Mouth is still installed.

You need: the OP-1 with Mouth on it, the local workshop's core **3.3.2-vp15** (it adds the carry-over), the computer
with the workshop open, `build/bragi.knl`, `build/sleipnir.knl`, and the `bragi/presets` folder. About 40 minutes.

Words used here:

1. **Synth key:** the key with the blue wave symbol (synth mode).
2. **Sound keys 1–8:** the keys that pick one of the eight synth sounds.
3. **T1, T2, T3, T4:** the four keys for the engine, envelope, effect and LFO pages.
4. **Press a knob:** push the knob down until it clicks. **Turn one click:** turn it until you feel one notch.
5. **A middle key:** any white key near the middle of the keyboard, at the normal octave.


## 0.7.1: the woodcut head, five BODY names, BABBLE by default

1. Install `build/bragi.knl` and pick Bragi on a sound.
   - Expect: Bragi's bearded head at the top, a small mouth in his beard, nothing touching the vowel strip.
2. Watch for 15 seconds without playing.
   - Expect: every 2 to 3 seconds he turns his head left or right (both happen), leans a little, and looks back. No flicker.
3. Turn blue from "ee" to "oo", holding a key.
   - Expect: the mouth goes wide, then open with a red tongue at "ah", then a small round "o". It stays inside the beard.
4. Turn green across its whole range.
   - Expect: the label reads bass, baritone, tenor, alto, soprano.
5. On the settings page (Shift + Help, then T3), find BRAGI.
   - Expect: VOICE is BABBLE unless you picked ARTICULATE before; with ARTICULATE, the screen shows the whole word `articulate` at the top right, nothing cut off.
6. Open the monitor (Shift + Help, then T1) with Bragi talking. Report the CPU figure.

## 1. Coming from Mouth (0.6.0)

1. **Before installing, write down what Mouth has now.**
   1. Hold **Shift** and press **Help**, then press **T3**: the settings page. Turn to the page titled **MOUTH** and
      write down its **VOICE** (ARTICULATE or BABBLE).
   2. Press the **synth key** and write down which **sound keys 1–8** play a Bragi sound (its screen shows the drawn
      mouth). On one of them, push **orange** until it clicks and write down **pauses on** or **pauses off**, then push
      orange again.
2. **Install.** In the workshop, switch to core **3.3.2-vp15** (it may install by itself as part of the next step).
   Under **Your plugins**, remove **mouth**, add `build/bragi.knl`, and put `build/sleipnir.knl` in place of the one
   you have (Sleipnir, or Shortcuts as it was called before). Press **Review changes**, then **Send to OP-1**.
   - Expect: the OP-1 restarts, and the workshop says the plugins are installed.
3. Open the settings page again (Shift + Help, then T3) and turn through its pages.
   - Expect: a page titled **BRAGI** with the **VOICE** you wrote down. No MOUTH page.
4. Press the **synth key** and press each sound key you wrote down.
   - Expect: each one shows the drawn mouth and plays as before, with the same knob values. Press **T1** and turn
     **blue** until the engine names show: it says **bragi**, not iter.
5. On the sound where you checked the pauses, push **orange** until it clicks.
   - Expect: **pauses on** or **pauses off**, as you wrote down. Push orange again.
6. Hold **Shift** and press a **sound key** to open the preset list. Turn **blue** to the old **mouth** folder (if it
   is still on the disk) and load any sound from it.
   - Expect: it loads as Bragi (the drawn mouth), not the stock iter screen.
7. Press your Sleipnir chord that says `mouth.voice next` (SHIFT + MIC + COM, if you kept it).
   - Expect: VOICE flips (the `babble` tag appears or goes away on Bragi's screen). The line can stay as it is.
8. Set VOICE to the other choice on the settings page, then switch the OP-1 off and on.
   - Expect: VOICE keeps your new choice (the copy from Mouth happened once and doesn't happen again).

## 2. Pick Bragi for a sound

1. Press the **synth key**, then **sound key 8** (or any sound you don't mind changing).
2. Hold **Shift** and press **T1**. A list of engines appears.
3. Turn **blue** until **bragi** is highlighted, then press **T1**.
   - Expect: a new screen. At the top, a drawn mouth: white lips, a grey line of upper teeth, a red tongue. In the middle, a grey line with small ticks and the
     words "ee", "ah", "oo" under it, and a short blue mark above it. At the bottom, four labels in blue, green,
     white and orange: **vowel ah**, **body man** (or woman), **breath** with a percentage, **vibrato** with a
     percentage.
   - If the screen looks wrong (words overlapping, cut off, or missing), take a photo.

## 3. The first sound

1. Hold a middle key for about three seconds, then let go.
   - Expect: a voice babbling made-up syllables, about four a second, mostly around "ah". The mouth on screen opens
     and closes with the syllables (pressing shut, puckering or smiling on some of them), and a white dot hops left and right along the grey line.
   - When you let go: the babbling stops, and the voice fades out on one vowel. It should not keep babbling while it
     fades.

## 4. Talk speed (blue's page 2)

1. Press **blue**.
   - Expect: the blue label changes from "vowel" to **talk**, with **1/8** under it, and a second blue line appears
     above the blue line at the bottom.
2. Hold a middle key. Turn **blue** left one click at a time until it reads **off**.
   - Expect: each click is slower babbling (1/4t, 1/4, 1/2), then at **off** a steady "ah" with no syllables, and the
     mouth stops moving.
3. Still holding the key, turn **blue** right one click at a time until it reads **1/32**.
   - Expect: each click is faster babbling: 1/2, 1/4, 1/4t, 1/8, 1/8t, 1/16, 1/16t, 1/32. At 1/32 it's a fast
     chatter.
4. Turn it back to **1/8**. Press **blue** again.
   - Expect: the label goes back to **vowel**, and the second blue line disappears.

## 5. Talk follows the tempo

1. Press the tempo (metronome) key and set the tempo to **60** BPM with the knob it shows. Go back to the synth
   (synth key). Hold a middle key.
   - Expect: slow babbling, about two syllables a second.
2. Set the tempo to **120** BPM the same way, go back, and hold the key again.
   - Expect: twice as fast, about four a second.
3. Optional: start the sequencer playing a pattern on this sound. Expect the syllables to land in time with the notes.

## 6. Words (green's page 2)

1. Press **green**.
   - Expect: the green label reads **word**, with **key** under it.
2. Play the same middle key four times, holding each for about one second.
   - Expect: the same "word" (the same pattern of syllables) every time.
   - Then hold the same key for about four seconds.
   - Expect: a few syllables, a short silence, then the same syllables again, over and over. Some syllables start
     with a puff of air ("p"-like) or a short hiss ("s"-like).
3. Play the key next to it, the same way.
   - Expect: a different word.
4. Turn **green** right one click.
   - Expect: it reads **1**.
5. Play the two keys again.
   - Expect: now both keys say the same word (at their own pitches).
6. Turn **green** left until it reads **key** again. Press **green** to go back.

## 7. Wild (white's page 2)

1. Press **white**.
   - Expect: the white label reads **wild** with **50%** under it.
2. Hold a middle key. Turn **white** left, one click at a time, to **0%**.
   - Expect: the syllables get gentler and stay near "ah"; it sounds like mumbling.
3. Turn **white** right to **100%**.
   - Expect: the syllables jump between very different vowels, with sharper starts ("b", "p", "m", "s", "w", "y"-like), and the
     rhythm sometimes skips a beat.
4. Turn it back to **50%**. Press **white** to go back.

## 8. Page 1 knobs

Turn blue's page 2 (talk) to **off** first (step 4), so you hear one steady vowel. Hold a middle key for each.

1. **Blue (vowel):** turn slowly from fully left to fully right.
   - Expect: "ee" slides through "eh", "ah", "oh" to "oo", with no clicks. The label reads ee, ih, ay, eh, a, ah, aw,
     oh, oo along the way, and the mouth changes from wide and smiling ("ee") to open with the tongue showing ("ah") to
     small and puckered ("oo"). Every vowel about
     equally loud.
2. **Green (body):** turn from fully left to fully right.
   - Expect: the same note goes from a huge, dark voice to a tiny, bright one. The label reads giant, man, woman,
     child, tiny, and the mouth gets smaller (it fills a good part of the top of the screen at "giant"). About equally loud all the way.
3. **White (breath):** turn to fully right.
   - Expect: a whisper with only a faint pitch, and the lips slightly parted. Turn it back to about 10%.
4. **Orange (vibrato):** fully left, then halfway, then fully right.
   - Expect: fully left, no vibrato (just a slight natural wander). Halfway: a wide vibrato that starts within a
     quarter second, and the mouth wobbles with it. Fully right: a fast warble, and the label reads **warble**
     instead of vibrato.

Turn talk back on (blue's page 2 to **1/8**) when done.

## 9. Chords, voice stealing and range

1. Hold six keys at once (both hands).
   - Expect: a small choir, every voice babbling on its own. No distortion or crackle. Several white dots on the
     strip.
2. Keep holding five of them and play a seventh key a few times quickly.
   - Expect: no clicks when the new notes start.
3. Turn talk **off**. Play the lowest and highest keys, shifting the octave down and up as far as it goes.
   - Expect: a voice at every key: no silence, squeals or sudden loud notes at either end.

## 10. CPU

1. Hold **Shift** and press **Help** to open the clock screen, then press **T1**: the resource monitor.
2. Turn **blue** until the bottom line starts with **2/6 synth**.
3. Go back to the synth (synth key), turn talk to **1/32** and wild to **100%**. Return to the monitor (Shift + Help,
   T1). Hold six keys.
   - Write down the number after "synth".
4. Turn **blue** on the monitor until it shows **5/6 pk**. Press any knob to restart it, hold the six keys for a few
   seconds, and write down the number after "pk".
   - Expect: both well under 100. If the OP-1 shows "bragi muted: too slow" or "audio overload" at any time, write
     down when.

## 11. Presets and the LFO

1. **Copy the presets.** Hold **Shift** and press **COM**, then press **T3** (disk mode). On the computer, copy the
   `bragi/presets/bragi` folder into the OP-1 disk's `synth` folder (so the disk has `synth/bragi/babble.aif` and the
   rest). Eject the OP-1 disk.
   - Expect: the OP-1 restarts by itself, shows "Created synth patch." for each sound, and waits for a key press.
     Press any key.
   - If it shows **Failed to create synth patch** instead, the OP-1 is full of user sounds (it deletes the ones it
     can't take). Go back to disk mode, delete a preset folder you don't use from `synth`, copy the `bragi` folder
     again, and eject.
2. **Open a preset.** Press the **synth key**, then hold **Shift** and press a **sound key** (say 7).
   - Expect: a list of sounds. Turn **blue** to the **bragi** folder (it may be listed by engine or by folder name),
     and **green** to pick a sound in it. Write down which key you pressed to load it.
3. Load **babble** and hold a middle key.
   - Expect: babbling, and the **blue mark on the strip moves slowly by itself** (that's the LFO). The T4 LFO
     indicator shows it's on.
4. Load **talking wah**, hold a key.
   - Expect: no syllables, but the vowel sweeps quickly back and forth ("wah-wah-wah") and the blue mark swings
     widely.
   - If the blue mark doesn't move in 3 or 4, the LFO isn't reaching blue: press **Shift + T4**, write down the LFO
     type shown, and what its four values on screen are.
5. Play each of the other presets briefly: **choir ah** (hold a chord), **giant monk**, **chatterbox**, **whisper
   talk**, **robot words**, **warble diva**.
   - Expect: each sounds like its description in the README. Note any that are too quiet, too loud, or not what the
     name suggests.
6. **Press T4** on babble.
   - Expect: the LFO switches off; the blue mark stops moving. Press **T4** again to switch it back on.

## 12. Keeping settings

1. On sound 8 (from section 2), set talk to **1/16**, word to **3** and wild to **80%**.
2. Switch the OP-1 off and on again. Press the synth key and sound key 8.
   - Expect: Bragi is still the engine, and pressing blue, green and white shows 1/16, 3 and 80%.

## 13. Pitch and low end (0.5.1)

1. Turn talk **off** (blue's page 2), set blue to **ah** and orange fully left. Open your tuner app and hold middle C
   at octave **+0**.
   - Expect: the tuner reads **C** (it used to read G5).
2. Try **ee** and **oo** on the same key.
   - Expect: C each time.
3. Shift the octave to **+1** and **+2** and play a few notes on **ah**.
   - Expect: still a voice with some body, not thin and squeaky. At +2 it gets close to a pure, flute-like tone; that's
     how real high voices behave.
4. Repeat section 10 (CPU) once: hold six keys with talk at **1/32** and wild at **100%**, and write down "synth" and
   "pk" again. The new low end costs a little; "pk" should still be well under 100.

## 14. Sharper screen lines (0.5.2)

1. Play and hold a key on **ah**, so the mouth opens, and look closely at the screen.
   - Expect: the lips, the vowel strip and the line under each knob's value look crisp: no soft, doubled or half-lit
     rows. The lips are a touch bolder than before.
2. Turn blue slowly from **ee** to **oo** while holding the key.
   - Expect: the mouth still moves smoothly, without jumping or shimmering.

## 14. Two voices: ARTICULATE and BABBLE (0.5.6)

1. Hold **Shift** and press **Help**, then press **T3**: the settings page. Turn through its pages to the one titled
   **BRAGI**.
   - Expect: one row under blue, **VOICE ARTICULATE** (or **VOICE BABBLE** if you chose it before: your choice carries
     over).
2. Turn **blue** one click each way.
   - Expect: the choices go ARTICULATE, BABBLE.
3. Set **BABBLE**, press the synth key and play Bragi.
   - Expect: `babble` in grey in the top-right corner of Bragi's screen, and the brighter, chattier sound.
4. Hold a long note with talk on, and switch VOICE back to **ARTICULATE** (settings page or your Sleipnir chord)
   while it plays.
   - Expect: the sound changes at once without a click or stopping; the `babble` tag goes away.
5. With Sleipnir: your `bragi.voice next` (or `mouth.voice next`) chord flips between the two each time, and the tag
   follows.
6. Switch the OP-1 off and on.
   - Expect: VOICE keeps the last choice.

## 15. Pauses on orange's page 2 (0.5.6)

With VOICE on **ARTICULATE**, talk on at **1/8**, on a Bragi sound:

1. Push **orange** until it clicks.
   - Expect: the orange label at the bottom changes to **pauses on**, with a second orange line above the orange one.
2. Hold a key.
   - Expect: a word of a few syllables, a short silence, the same word again.
3. Turn **orange** left one click.
   - Expect: **pauses off**. The silences go: the word repeats straight on, and the vowel glides into each repeat.
4. Turn **orange** right one click.
   - Expect: **pauses on**, and the silences come back.
5. Push **orange** again.
   - Expect: the label goes back to **vibrato** (or **warble**); turning orange changes the vibrato as before.
6. Set pauses **off**, save the sound (hold its sound key for five seconds), pick another slot and come back, or switch
   the OP-1 off and on.
   - Expect: pauses still **off** on that sound; another Bragi sound still pauses.
7. Point an LFO (T4) at orange and push orange to page 2 while it runs.
   - Expect: the LFO keeps moving the vibrato; page 2 only changes what your hand turns.

## What to report

1. Any step where something was different (step number and what happened), and any photos of the screen.
2. Section 1: anything that did not carry over from Mouth (VOICE, a sound, PAUSES, a preset, the chord).
3. Section 10's two numbers ("synth" and "pk"), and section 13's.
4. Section 11: which key loaded a preset, and whether the blue mark moved in 3 and 4.
5. Anything that didn't sound fun, too loud or too quiet.
