# Hamr 0.1.0 device test

About 20 minutes. You need the new core first (it adds the call Hamr uses to list your saved sounds). Things to send
back are marked **send**; a screenshot does for any of them.

## 0. Install

1. In PowerShell, switch the local workshop to the new core:
   `D:\src\op-1\my repos\local-workshop\use-site.ps1 -Site 3.3.2-vp5`
2. Open http://localhost:8766 in Chrome or Edge, connect the OP-1, and run **Review changes**. It updates the core
   to 3.3.2-vp5. Let the OP-1 restart.
3. In the same page, add `D:\src\op-1-tools\build\hamr.knl` under **Your plugins**, send it, and let it restart.

## 1. Two saved sampler sounds

1. Press the synth key (blue wave), then sound key **1**.
2. Press Shift + T1, turn the blue knob to **sampler**, press T1.
3. Press the input key (top right, microphone), hold a keyboard key while the sound plays (a gull, a voice,
   anything), about **3 seconds**, then let go.
4. Hold sound key **1** for about 5 seconds. If a naming screen comes up, type a short name (say `gull`) and press
   sound key 1 again.
5. Do steps 1 to 4 on sound key **2** with a different sound, only about **1.5 seconds** long, and a different name.

## 2. Pick the two sounds

1. Press sound key **3**. Press Shift + T1, turn the blue knob to **hamr**, press T1.
2. Expect the top row "hamr 0.1.0", then rows starting "a" and "b". The fourth row says "looking for saved sounds"
   for a moment, then "pick two sounds".
3. Press the **blue** knob once. Row "a" gets a ">". Turn blue slowly: it steps through your saved sampler sounds by
   name, with a count like "3/12". Stop on the first sound you saved. Press blue again.
4. Press the **green** knob once, turn it to the second sound, press green again.
5. Within a second the fourth row says "analysing" with the sound's name and a percentage, and a bar fills under it;
   then the same for the second sound; then "ready: play". **Send:** roughly how many seconds it took.
6. While it analyses, try the OP-1 for a few seconds: press sound key 1 and play a few notes, press sound key 3
   again. **Send:** does it feel **fine**, **a bit slow** or **bad**?

## 3. Play it

1. On sound key 3, play a few keys around the middle. You should hear one voice that has something of both sounds.
2. Hold a key and turn **blue** slowly from left to right: it should move from the first sound to the second.
3. Turn **white** all the way left and play: the note holds one moment (frozen). Middle: plays as recorded. All the
   way right: twice as fast. Put it back in the middle.
4. **Send:** a screenshot while holding one key for 2 seconds (the "cpu" row), and one while holding three keys.
5. **Send:** the "files:" row (the two saved sounds' lengths). It tells whether a short sound is saved short or
   padded to 6 seconds.
6. **Send:** how it sounds, in your words, and anything odd (clicks, buzzing on high keys, silence).

## 4. After a restart

1. Switch the OP-1 off and on. Press the synth key, then sound key 3.
2. Expect "loading" briefly, then "ready: play", with no "analysing": the analysis was kept.
   **Send:** whether it analysed again.

## 5. Change one sound

1. Press blue, turn it one step to another saved sampler sound, press blue again.
2. Expect "analysing" for that sound only (unless it was analysed before), then "ready: play".
