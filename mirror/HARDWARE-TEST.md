# Mirror: hardware test (1.1.0, MIDI thru)

Can the phone show the OP-1's screen and play it from the AKAI at the same time, with no computer? About 20 minutes.

You need: the OP-1 on Hundekraft 3.3.2 with the **mirror** plugin installed, the Pixel 5a, the powered USB hub and its
power supply, the phone's USB-C OTG adapter, the OP-1's USB cable, and the AKAI keyboard with its USB cable.

If the OP-1 has **Bifrost** installed, check that its **USB KEYBOARD** row is off (**Shift** + **Help**, **T3**, then
**Shift** + turn **blue** to the **BIFROST** page): in this test the phone runs the USB, not the OP-1.

## 1. Install the app

1. Plug the phone into the computer (USB debugging on). From the repository root, in Git Bash:
   ```bash
   dotnet build mirror/mobile -t:Run -f net10.0-android
   ```
   - Expect: OP-1 Mirror opens on the phone and says it can't find the OP-1.
2. Unplug the phone from the computer.

## 2. Mirror alone, through the hub

1. Plug the hub's power supply in. Plug the OTG adapter into the phone and the hub's cable into the OTG adapter.
2. Plug the OP-1's USB cable into the hub and into the OP-1. Allow OP-1 Mirror to use the device if Android asks.
   - Expect: the OP-1's screen shows on the phone within a few seconds.
3. Tap the phone's screen once.
   - Expect: the controls appear. The bottom row has **MIDI thru** (on), **Clock thru** (off) and a **Panic** button.
     The status line at the bottom ends with **Thru: no keyboard**.

## 3. Add the keyboard

1. Press the **synth key** on the OP-1 and pick any sound.
2. Plug the AKAI into the hub.
   - Expect, within a few seconds: the status line changes to **Thru:** and the AKAI's name. The OP-1's screen keeps
     showing on the phone.
3. Play single keys, then chords, soft and hard.
   - Expect: the OP-1 plays them, louder for harder hits, with no stuck notes.
4. Move the AKAI's pitch bend wheel while holding a key.
   - Expect: the OP-1's pitch bends and comes back.
5. Play fast runs for about 30 seconds while turning the OP-1's blue encoder now and then.
   - Expect: every note plays; the picture on the phone keeps up with the encoder; no clicks or drop-outs in the sound.

## 4. Unplug and replug

1. Hold a chord on the AKAI and, while holding it, unplug the AKAI from the hub.
   - Expect: the OP-1 stops the chord at once. The status line goes back to **Thru: no keyboard**. The picture keeps
     going.
2. Plug the AKAI back in and play.
   - Expect: its name returns and the OP-1 plays.
3. While playing the AKAI, unplug the OP-1's cable from the hub, wait 5 seconds, plug it back in.
   - Expect: the phone says the OP-1 was unplugged, then the picture returns within a few seconds and the AKAI plays
     the OP-1 again.

## 5. Switch thru off and on

1. Tap the phone's screen for the controls. Switch **MIDI thru** off. Play the AKAI.
   - Expect: the OP-1 stays silent; the **Thru:** part of the status line is gone.
2. Switch **MIDI thru** back on and play.
   - Expect: within a second or two the status line names the AKAI again and the OP-1 plays.

## 6. Panic

1. Press **Panic** while not playing.
   - Expect: nothing changes in the sound or the picture. (This only checks it does no harm; a real stuck note is hard
     to make on purpose.)

## 7. Ten minutes

1. Play freely for about ten minutes, with the phone showing the OP-1.
   - Expect: no stuck notes, no frozen picture, no restarts, and the hub and phone don't get hot.

## Report back

1. Which steps passed, and anything that didn't behave as described.
2. Optional: the status line's **lost** number at the end of step 7 (0 is ideal).
