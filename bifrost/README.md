# Bifrost

Plug a USB MIDI keyboard straight into the original OP-1 and play it, no computer in between. A Hundekraft feature
plugin for Hundekraft 3.3.2. Named for the rainbow bridge between the worlds: it carries your notes from the keyboard
to the OP-1.

You need a **mini-USB OTG adapter** (or an OTG cable): mini-USB plug on one end, full-size USB socket on the other. It
has to be a real OTG one, which connects the plug's ID pin to ground; many sold as "OTG" are plain plugs that look the
same and do nothing. The cable that came with the OP-1 is not one.

Status: 0.4.1. 0.1.0 played an AKAI MPK mini Plus on the OP-1 (connect, unplug and replug, pop-ups). 0.2.0 added the
knob map; on the device its knobs (then in Absolute mode) were range-limited and slow, and the page-2 knobs could fall
back to page 1. 0.3.0 fixes learning's absolute/relative test and the page-2 guess, and adds KNOB SPEED and
KNOB ACCEL. 0.4.0 sends the OP-1's tempo to the device as MIDI clock (SEND TEMPO). 0.4.1 names each knob to learn by the OP-1 encoder it will turn, not by where it sits on the controller. Not yet tried on the OP-1. Grown from [research/usbprobe](../research/usbprobe/README.md). See
[HARDWARE-TEST.md](HARDWARE-TEST.md).

## What it does

1. **It starts by itself.** While no computer is plugged in, Bifrost checks every 5 s whether an OTG adapter is in.
   When one is, it switches the USB port's 5 V on and waits for a device.
2. **A MIDI device just plays.** Any class-compliant USB MIDI keyboard or controller. A pop-up shows its name
   ("MPK mini 3 connected"), and the OP-1 plays it as it plays MIDI from a computer: velocity, the OP-1's MIDI channel
   and everything Hundekraft does with MIDI.
3. **Unplug and replug the keyboard** whenever you like ("... unplugged"). The 5 V stays on while the adapter is in.
4. **Take the adapter out** and the USB port goes back to normal for the computer, the workshop, disk mode and Mirror.
5. **The OP-1's tempo goes to the device** as MIDI clock (SEND TEMPO, on by default), so its arpeggiator can follow
   the OP-1. The clock runs all the time a device is connected, with a start on connect.
6. **A device that isn't MIDI** (a flash drive, a mouse) gets "not a midi device" and is left alone.
7. **Knobs turn the OP-1's encoders.** Learn your controller's knobs once (LEARN KNOBS on the BIFROST settings page,
   then turn them in order). The first four turn blue, green, white and orange on page 1, the next four on page 2.
   Bifrost pushes an encoder to the right page for you, and turns rather than sets, so nothing jumps between sounds.
   It works with any plugin's page 2, orange too. See the manual's knobs chapter.
8. **Turn it off** on the settings page: **Shift** + **Help**, then **T3**, then Shift + turn blue to **BIFROST**, and
   set **USB KEYBOARD** off. Off, the USB port is exactly as stock.

Limits: notes go one way, keyboard to OP-1 (only the tempo goes back); one device at a time, no hubs; while
a device is plugged in the OP-1 powers it from its battery and doesn't charge.

## How it works

The facts, and where each came from, are in [research/usbhost](../research/usbhost/README.md) and the usbprobe
history in [research/usbprobe](../research/usbprobe/README.md). In short:

1. The OTG adapter's grounded ID pin lets the OP-1's USB controller (the BF52x's Mentor MUSB) be the host.
2. The port's 5 V comes from the OP-1's power controller: bit 0 of R246's power-output byte (`0x01DE4F79`), sent as the
   command `{1, byte}` to device 9 through `0x01A69024`, as R246 sends bit 1 of the same byte.
3. The USB controller never sees that 5 V as a host, so it raises VBUS errors that mean nothing here; and started with
   the 5 V already up, it takes the device side. The order that works: session off, power off until VBUS has fallen,
   power on, wait for VBUS valid, then the session.
4. Host mode runs polled with the controller's interrupt enables off, so R246's USB handler stays out. R246's
   "USB plugged" counter (`0x018B62A8`) is kept at 0 so its charging code doesn't start.
5. The keyboard's USB-MIDI packets go into R246's own USB-MIDI receive ring (`0x01AB0510`), so the stock parser plays
   them as MIDI from a computer.

| File | What |
| --- | --- |
| `plugin/bifrost.c` | The feature: the states (idle, probe, start, waiting for a device, running), the settings row, the pop-ups. |
| `plugin/bf_usb.c`, `bf_usb.h` | The USB controller as a host, the port's 5 V, enumeration, MIDI into the receive ring. |
| `plugin/bf_knobs.c`, `bf_knobs.h` | The knob map: learning, pushing an encoder to the right page, turning it. |
| `plugin/knobmap.h` | Knob learning, absolute or relative, and detents, with no hardware in them. |
| `plugin/usb_desc.h` | Descriptor parsing, device names and ring words, with no hardware in them. |
| `plugin/test/host_test.c` | Host test for `usb_desc.h` and `knobmap.h`. |
| `manual/manual.html` | The manual. |
| `HARDWARE-TEST.md` | The device test. |

## The knob map

1. A knob's CC (from the device, before it reaches the OP-1) is one of the learned knobs: knob 1-4 wants its encoder's
   page 1, 5-8 page 2. Its value becomes detents: a position's change, or a relative knob's step (two's complement or
   offset binary, told apart while learning).
2. On a plugin engine's main page (screen `0x14`), if the encoder shows the other page, Bifrost pushes it (key code
   `0x3B + k` through `op1_key_push`) and waits for `op1_eng_page[k]` to follow. A push that switches nothing within
   400 ms means that knob has no page 2 on this sound (a latch, say): Bifrost pushes again, which undoes a latch, and
   turns page 1 for the next 5 s, then tries again.
3. Then it turns the encoder as Hundekraft's MIDI encoder CCs do: ticks into R246's accumulators (`0x01DD5250`, two a
   detent) and `KeyHandler::signal` (`0x019C2F04`).
4. KNOB SPEED multiplies the detents (1x..4x); KNOB ACCEL multiplies quick steps (a knob's messages 8 / 16 / 32 ms
   apart count 4x / 3x / 2x).
5. Learning tells a relative knob by a repeated value (a steady turn sends the same step again); an absolute knob
   never sends the same position twice in a row.
6. The learned knobs are saved as `bifrost.kn` and `bifrost.k0`..`k7` (mode << 16 | channel << 8 | CC).

## Tempo out

1. The feature's `tick` hook (audio thread, every 64-sample block) counts MIDI clock pulses, 24 a beat, from R246's
   beat length (`op1_beat_t.len`: the BPM setting, or the MIDI clock the OP-1 follows). It runs free in real time, so
   it goes on while the tape is stopped.
2. The main loop sends the counted pulses (USB-MIDI `0F F8 00 00`) to the device's MIDI OUT endpoint through our TX
   endpoint 2, one packet at a time. A backlog of more than four pulses (a slow pass) is dropped rather than sent in a
   burst.
3. A start (`FA`) goes first, when a device with a MIDI OUT endpoint connects or SEND TEMPO goes on; a stop (`FC`) when
   SEND TEMPO goes off.

## Build and test

```bash
tools/build.sh bifrost      # build/bifrost.knl
gcc -Wall -Wextra -I bifrost/plugin bifrost/plugin/test/host_test.c -o /tmp/bf && /tmp/bf
```

Install `build/bifrost.knl` from the workshop's **Your plugins** page.
