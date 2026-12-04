# blendprobe device test

About 15 minutes. You'll need a few numbers off the screen; the list to send back is at the end.

## 0. Install and set up

1. In the local workshop (http://localhost:8766), add `build/blendprobe.knl` under **Your plugins**, send it to the
   OP-1 and let it restart. Leave your usual plugins switched on: the memory number in step 4 depends on them.
2. Press the synth key and pick **slot 1** the usual way. Press Shift + T1 and turn to the **sampler** engine.
   Press the **input key** (top right, microphone symbol), hold any keyboard key while you say or play something for
   about 3 seconds, and let go.
3. Do the same on **slot 2** with a different sound, about 3 seconds.
4. Pick **slot 3**, press Shift + T1 and turn to **blendprobe**. Expect a screen of text, the top row starting
   "blendprobe 0.1.1".

## 1. Other slots' recordings (rows 6 to 8)

Each slot shows as its number, then `--` (no recording buffer), or its length in seconds and a 4-character code.

1. Write down rows 6 to 8. Expect slots 1 and 2 at about 3.0 with codes; note what the other slots show.
2. Pick slot 1, play a few keys, then pick slot 3 again. Wait 2 seconds. Do slots 1 and 2 show the same lengths and
   codes as before?
3. Pick slot 1, record a new 2-second sound over it (as in step 0.2), then pick slot 3. Wait 2 seconds. Expect slot 1's
   length near 2.0 and a different code.
4. Switch the OP-1 off and on. Pick slot 3. Wait 2 seconds. Do slots 1 and 2 show the same as at the end of step 3?

## 2. The CPU clock (row 4)

1. On slot 3 (blendprobe), hold any keyboard key for 2 seconds. It makes no sound.
2. Expect row 4 to say "measured". Write down the number before "mhz".

## 3. How long the main loop may work (rows 2 and 3)

Row 2 shows the slice, passes a second and the longest gap between passes ("max", in ms); row 3 shows FFTs a second and cycles each.

1. With the slice at 0 ms (it always starts there), press the green knob once to reset, wait 3 seconds, and write
   down rows 2 and 3.
2. Turn the blue knob one click to the right (slice 1 ms). Press green, wait 3 seconds, write down rows 2 and 3.
3. Then try the OP-1 for about 20 seconds: press the tape key and back, turn knobs on slot 1's sound, play keys,
   switch slots. Say how it feels: **fine**, **a bit slow** or **bad**.
4. Repeat 2 and 3 for each click of blue: 2, 5, 10, 20, 50 ms. You can stop once it feels bad.
5. Turn the blue knob all the way left (back to 0 ms) when done. A restart also puts it back to 0.

If the OP-1 gets too slow to use, switch it off and on: the slice starts at 0 again.

## 4. Memory (row 5)

Write down row 5. Expect "buf 524288 ok" if the full 512 KiB was free, a smaller number if not, or
"buffer none".

## Send back

1. Rows 6 to 8 after steps 1.1, 1.2, 1.3 and 1.4 (or just "same", "changed as expected", etc.).
2. The MHz number.
3. For each slice: passes/s, longest ms, FFTs/s, cycles each, and fine / a bit slow / bad.
4. Row 5, and which other plugins were switched on.
