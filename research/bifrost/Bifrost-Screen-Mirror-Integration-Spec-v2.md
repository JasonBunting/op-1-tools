# Bifrost — Multi-Device USB Hosting and Portable Screen Mirror

**Revision:** 2.0 (supersedes the original concurrent MIDI and display mirroring specification)  
**Status:** Proposed engineering specification; feasibility gates precede implementation  
**Target:** Original Teenage Engineering OP-1, custom Hundekraft firmware, Opus-derived Bifrost USB MIDI host, existing Screen Mirror project, Android  
**Primary objective:** Laptop-free simultaneous USB MIDI keyboard input and OP-1 screen mirroring to a phone.

## 1. Context and priorities

Bifrost is a working USB MIDI host implementation developed using Opus as its foundation/reference. It is already integrated into a custom Hundekraft environment. Extend that work rather than treating Opus as an unrelated implementation to discover or restarting the firmware project.

The OP-1 has one physical USB connection. Bifrost uses it in host mode for a keyboard, while the existing Screen Mirror arrangement uses the OP-1 in USB peripheral mode. The desired setup must allow both activities concurrently without a laptop, cable swapping, or repeated USB role switching.

Priority order:

1. **Primary:** OP-1/Bifrost remains USB host; a hub connects a MIDI keyboard and Android phone as peripherals. The phone functions as a detachable display.
2. **Practical fallback / development tool:** Android remains USB host, connects to the keyboard and OP-1 through a hub, and runs Screen Mirror with MIDI Thru. The same topology on a PC is useful for diagnostics, not the desired final setup.
3. **Optional reference research:** EP-136 K.O.–sidekick behavior and firmware, if actual multi-device USB host capability is established.
4. **Optional hardware fallback:** Dedicated multi-bus MIDI router, only if justified by measured compatibility and portability.

Do not make a Windows MIDI Thru implementation a prerequisite for primary Bifrost development. Do not commit to a large firmware rewrite before the feasibility investigation. Preserve all existing working Bifrost and Screen Mirror functionality.

## 2. Target architecture and constraints

```text
                OP-1 / custom Hundekraft
                   Bifrost (USB host)
                           |
                Proven host-mode adapter
                           |
                  Powered USB data hub
                   /                 \
    USB MIDI keyboard (device)     Android phone (device)
           notes / CC / etc.       USB MIDI peripheral mode
                   |               Screen Mirror application
                   v                      ^     |
               OP-1 synth                 |     |
                               screen data + protocol control
```

There is one USB host per bus. A hub expands that host's downstream connectivity; it does not let the OP-1 act as host and peripheral simultaneously. Android must expose an actual USB MIDI device function, not merely an app-local virtual MIDI port. The hub and adapter must support the required data and power behavior. Use the already-proven Bifrost host-mode adapter, not an arbitrary connector gender changer. The original OP-1's connector is Mini-USB; connector shape alone does not establish compliant role signaling.

Use a known-good self-powered data hub initially. Verify power budgets, VBUS sourcing, backfeed protection, charge behavior, and voltage stability. Do not use improvised power injection or noncompliant Y-cables. A compact battery-powered hub or power bank arrangement can be evaluated after bench validation; laptop-free does not imply that the OP-1 must power every attached device itself.

The proposed mirror transport is MIDI SysEx over USB MIDI 1.0. This is an assumption to confirm against the existing code, not authorization to redesign the wire protocol. If the mirror uses another USB interface or protocol, revise the transport design and feasibility assessment before implementation.

## 3. Phase A — Repository audit and baseline (required first)

Inspect the actual local Bifrost, custom Hundekraft, Opus-derived code/patches, and Screen Mirror sources. Use existing repositories, toolchains and build workflows. Record exact source revisions, file paths, function names, build commands and observed behavior. Establish a rollback method and back up relevant OP-1 data before firmware tests.

### A1. Bifrost and USB controller

- Identify exactly which Opus code, binary patches, reverse-engineered routines and other components Bifrost incorporates; distinguish upstream behavior from local modifications.
- Identify actual processor/USB controller, silicon revision if obtainable, host-mode register programming and existing low-level driver. The original OP-1 is Blackfin-based; do not assume a particular controller architecture or channel limit without evidence.
- Trace host-mode entry/exit, root-port attach/reset, address-zero enumeration, device address assignment, descriptor parsing, class binding, endpoint setup, RX/TX completion, interrupt/DMA usage and detach handling.
- Locate single-device assumptions: global address, descriptor storage, endpoint/FIFO ownership, singleton MIDI cable state, callback routing, transfer queues, and root-port-specific reset/disconnect logic.
- Determine whether the controller can select target device address and endpoint per transfer; whether endpoint resources are dedicated or can be safely multiplexed; how speeds, data toggles, NAK, STALL, timeouts and hub routing are handled. Consult the actual controller reference manual and errata.
- Determine whether host-mode MIDI OUT already works, in addition to receiving MIDI IN from a keyboard.
- Measure existing CPU, memory, audio timing and battery/power behavior. Identify firmware patch-space, stack/heap and real-time scheduling constraints.

Opus 2.0 Beta 5's public release announcement explicitly states that hubs are not supported. This is a relevant upstream limitation, not proof of the behavior or root cause in the local Bifrost build. Confirm whether local work has already changed any of it.

### A2. Screen Mirror

- Confirm actual USB interface, message format, directionality, handshake, frame size/cadence, compression, fragmentation, checksums and control/request messages, if applicable.
- Identify existing transport abstractions and whether capture, encode, send, receive, decode and render are separable from the current USB peripheral driver.
- Identify current Android implementation status, MIDI APIs, existing device discovery, permissions, threading and reconnect behavior. Retain the project's existing language/framework; do not create an unnecessary second application.
- Establish measured baseline display cadence, transfer volume (bytes/sec including overhead), frame latency, CPU and memory usage, and responsiveness during performance.
- Confirm normal MIDI input works while mirroring in the existing OP-1 peripheral topology.

**Deliverable A:** Short repository-specific findings report, hardware/controller evidence, source map, baseline results, proposed minimal change set, risk assessment and open questions. Do not infer a hardware limitation from a missing software implementation.

## 4. Reference implementations and research

### 4.1 TinyUSB — preferred external software reference

TinyUSB documents an embedded host stack with hub support and USB MIDI class drivers. Study it at a pinned revision, especially:

- [`src/host/hub.c`](https://github.com/hathach/tinyusb/blob/master/src/host/hub.c): hub class requests, port power/reset, interrupt status, connection changes and downstream device management.
- [`src/host/usbh.c`](https://github.com/hathach/tinyusb/blob/master/src/host/usbh.c): device/address tables, enumeration state machine, control transfers, class binding, scheduling and teardown.
- [`src/class/midi/`](https://github.com/hathach/tinyusb/tree/master/src/class/midi): MIDI host endpoint/interface binding, transmit/receive APIs and USB MIDI event packets.
- Host controller driver abstraction and existing controller-specific implementations, to identify which behaviors require hardware support.

Use TinyUSB as an architectural reference, not as an assumed drop-in replacement. Verify that the pinned revision's MIDI 1.0 host implementation supports multiple devices/interfaces; historical versions and external drivers may have single-device limits despite hub support in the core stack. Check licensing and attribution requirements for any reused code. Preserve Bifrost's working controller-specific implementation unless evidence justifies replacement.

### 4.2 EP-136 — conditional behavioral and firmware research

The owner suspects the EP-136 can host multiple MIDI peripherals. Its published guide confirms USB MIDI control and USB audio interface operation, but does not establish USB host or multi-device hub support. Multiple MIDI channels, logical ports, audio channels, or attached instruments on a computer-hosted bus are not evidence of multi-device hosting by the EP-136 itself.

**Cheap experiment:** With suitable compliant adapters and power, test a known-good class-compliant keyboard directly, then through a powered hub, then with a second distinguishable controller. Do not attach two host ports with an improvised cable. Verify actual bus role, VBUS behavior, enumeration, and independent traffic from both devices; a USB protocol analyzer can provide stronger evidence where available. Test with no PC or phone acting as host.

If host operation and the relevant functionality are confirmed:

1. Record exact EP-136 firmware version, test setup and observed USB behavior. Prefer protocol traces and descriptive evidence before disassembly.
2. Obtain the corresponding legitimate firmware update file from the manufacturer; preserve an unmodified copy and record hash/version.
3. Inspect update packaging and identify architecture, USB controller/stack signatures, descriptors, hub class requests, device state management, endpoint scheduling and MIDI class dispatch where identifiable.
4. Compare architectural findings with Bifrost and TinyUSB. Explicitly distinguish inferred behavior from code actually identified; different silicon may make low-level code unusable on the OP-1.
5. Use findings to guide a compatible implementation; do not transplant proprietary firmware binaries or code into Bifrost. Respect applicable licenses and legal constraints. No need to modify or flash experimental firmware onto the EP-136.

If hosting is not verified, stop this investigation unless there is a specific unresolved question the EP-136 could still answer. Do not make reverse engineering a dependency of Bifrost development.

## 5. Phase B — Feasibility experiments and go/no-go gates

Run the low-cost Android and OP-1 experiments independently where possible. Each gate requires recorded physical hardware results. Failures should identify the observed symptom, trace/log evidence, likely cause, and next bounded experiment.

| Gate | Experiment | Success criterion |
| --- | --- | --- |
| B1 | Existing Bifrost + direct keyboard; inspect logs/traces and baseline. | Existing behavior reproducible with a recovery path. |
| B2 | Target Android phone (initially Pixel 5a) in USB MIDI peripheral mode connected to a known-good PC host. | A test receiver/sender using Android's MIDI APIs exchanges channel messages and representative mirror SysEx in both directions; document USB configuration and reconnection behavior. |
| B3 | Known-good powered USB hub on Bifrost; single keyboard downstream. | Determine exact enumeration failure or success. If unsupported, implement only the minimal hub-class and address/transfer machinery needed to enumerate one downstream keyboard. |
| B4 | Bifrost directly connected to Android in verified peripheral mode. | Identify actual MIDI interface; exchange bidirectional messages including representative mirror payloads. If host MIDI OUT is absent, scope and implement it independently of the hub work. |
| B5 | Hub + two class-compliant MIDI peripherals, initially two controllers or controller and phone. | Distinct device addresses, endpoint identities, independent traffic and independent reconnects. No regression in standalone mode. |
| B6 | Hub + keyboard + Android; exercise sustained representative mirror traffic while playing. | Both paths work concurrently within measured controller, CPU, memory, power and latency constraints. |

Do not require B3 to succeed before running B2 or B4. If B3 fails because there is no hub driver, that is expected research work, not a final no-go. If B2 fails because the phone does not expose a usable MIDI device function, investigate OS configuration and actual API availability before assuming firmware changes can help. If B5/B6 is blocked by demonstrated controller limitations or unacceptable real-time behavior, document alternatives and use the fallback in section 9.

Android-specific checks: verify that the USB MIDI function can be selected on the actual OS build, that the phone stays in peripheral data role through a downstream hub, and that the system exposes usable MIDI ports to the app. Determine whether selection must be manual after reconnect, and whether lock screen/power management affects the connection. Test actual power role and consumption; use wireless debugging if USB debugging conflicts with the required MIDI configuration.

## 6. Phase C — Minimal multi-device USB host implementation

Conditional on Phase A/B results. Extend the Opus-derived stack incrementally. Initial scope: one external hub, two downstream class-compliant USB MIDI 1.0 devices, one keyboard route and one mirror route. More ports, nested hubs, MIDI 2.0, arbitrary composite device classes, and generalized patchbay functionality are not initial requirements.

### C1. Hub enumeration and lifecycle

- Implement hub class detection (including interface-level class discovery as appropriate), descriptor parsing, port power management, attach debouncing, reset/enable, status/change handling and interrupt endpoint polling.
- Serialize address-zero enumeration; use unique assigned USB addresses and retain hub/port topology and device speed.
- Implement downstream control transfers and class binding without disrupting the existing root-port direct-device path.
- Select a supported hub topology/speed combination and document limitations. Validate full-/low-speed handling as applicable; if a high-speed host uses a transaction translator for downstream full-/low-speed devices, verify controller split-transaction support. Do not assume all combinations work or are required.
- A downstream disconnect must release its resources without treating it as root disconnect. Hub removal must invalidate its entire subtree. Bound retry/timeout behavior and recover cleanly after failed enumeration.

### C2. Device, endpoint and transfer state

Maintain a bounded device table with hub/port identity, assigned address, configuration, speed, class/interface bindings and lifecycle generation. Maintain endpoint state per device/interface/direction/endpoint, including packet size, scheduling, transfer ownership, relevant data toggles and error state. Separate USB device identity from MIDI cable number and MIDI channel. A device may expose more than one MIDI interface or virtual cable; do not conflate them.

Use the verified controller model to allocate hardware resources or multiplex them safely. Handle simultaneous pending transfers, NAK retry, short transfers, STALL/error recovery and detach during I/O. Late callbacks must not access a freed or reallocated device context. Keep bounded memory, diagnostic counters, and predictable execution time. No dynamic allocation or blocking in audio-critical paths unless existing architecture and measurements demonstrate safety.

### C3. MIDI host transport

- Preserve existing inbound performance path and full MIDI 1.0 channel message values (note on/off, velocity, CC, pressure, program change, pitch bend); handle note-on with velocity zero correctly.
- Implement or extend host MIDI OUT using USB MIDI 1.0 event packets and proper cable/CIN framing, including multi-packet SysEx. Maintain parser/reassembly state per endpoint/cable as applicable; preserve legal real-time interleaving and never interleave other non-real-time bytes inside a SysEx message.
- Route keyboard performance input into the OP-1 MIDI path. Route screen protocol exclusively to the selected mirror endpoint, not to every connected peripheral. Accept only intended mirror handshake/control traffic from the phone.
- Retain existing Bifrost clock/transport policy; any new forwarding of clock or arbitrary controller SysEx must be explicit and opt-in. Avoid automatic echo and feedback loops.
- Track active forwarded notes per source/channel and release affected notes on disconnect when practical. For overlapping sources or local playing, avoid global all-notes-off as the normal disconnect strategy; define panic recovery and prevent stuck notes.
- Identify mirror and keyboard by explicit selection or verified protocol handshake; never rely solely on arrival order or a transient device address. For identical peripherals, require explicit disambiguation if needed.

## 7. Phase D — Screen Mirror over Bifrost

Introduce a transport boundary only as needed to allow existing screen encoding and protocol logic to use either the existing OP-1 peripheral transport or the Bifrost host MIDI transport. Reuse the existing decoder/rendering behavior on Android, adding a peripheral-mode MIDI transport implementation through the existing framework/native MIDI API. Use actual system MIDI ports and confirm directionality empirically. Preserve Android host-mode behavior where implemented.

Schedule keyboard input and audio work ahead of optional display work. Use separate bounded traffic queues or equivalent mechanisms. Preserve complete MIDI/SysEx framing. Where compatible with the existing mirror protocol, coalesce obsolete frames or throttle screen updates when overloaded; if the protocol is incremental/delta-based, never discard dependent data without a defined resynchronization mechanism. Do not arbitrarily drop chunks of an in-flight SysEx message. Record frame drops/coalescing, resyncs, transfer errors, queue high-water marks, CPU and memory usage. Recover predictably after overload.

Provide minimal settings/status via existing Hundekraft/Bifrost settings and Android app UI: enable mirroring, select endpoint if required, show keyboard/phone connection state and meaningful errors. No dedicated Bifrost graphical screen is required. Avoid turning this project into a general MIDI router or a screen redesign.

## 8. Acceptance tests

Use actual hardware for USB role, enumeration, power, detach, latency and full end-to-end tests. Unit tests, simulated USB events, or an existing emulator can help test logic, but cannot establish controller compatibility. Record firmware/app revisions, adapter/hub/device models, OS build, test duration, power arrangement, and results.

| Test | Acceptance criterion |
| --- | --- |
| Direct keyboard regression | Existing Bifrost functionality and role switching preserved. |
| Existing mirror regression | Existing OP-1 peripheral-mode mirror works without changes in protocol or expected behavior. |
| Hub enumeration | One keyboard works behind the selected hub; two devices then enumerate with distinct addresses and route correctly. |
| Concurrent play and display | Laptop disconnected; keyboard plays chords, rapid notes, bends and CC while Android displays OP-1 screen. No stuck notes, corrupt frames or audio dropouts. |
| Independent reconnect | Unplug/replug phone while keyboard plays; unplug/replug keyboard while phone mirrors. Unaffected path continues where physical bus remains intact. Hub removal recovers safely. |
| Identity and isolation | No screen payloads sent to keyboard; no accidental echo, misrouting, stale-device access or selection by arrival order. |
| SysEx and overload | Representative fragmented payloads reassemble correctly; bounded queues under stress; recovery/resynchronization works. |
| Performance | Measure added MIDI latency/jitter and mirror frame cadence against baseline. Proposed initial goals: <=5 ms p95 added MIDI latency where measurable and >=90% of baseline display cadence under representative load; revise targets with evidence if necessary. No audio underruns. |
| Endurance | At least 10 minutes of dense concurrent traffic; then 30 minutes of representative use. No crashes, resource leaks, unrecovered protocol errors or stuck notes. |
| Power and portability | Works with a documented safe powered-hub configuration, without a computer; no unexpected resets or backfeed. Measure battery impact before selecting a compact power solution. |

Test filtering, packet parsing, address reuse, transfer cancellation, endpoint routing, note ownership, reconnect and overload in automated tests where practical. Keep diagnostics rate-limited and disabled or lightweight in production.

## 9. Fallback — Android-hosted MIDI Thru

If OP-1 hosting is blocked, or for a quick portable proof of concept:

```text
         Android phone (USB host)
           Screen Mirror + MIDI Thru
                     |
             Powered USB data hub
              /               \
       OP-1 (device)      MIDI keyboard (device)
```

Bifrost host mode is not active. Route keyboard MIDI to the OP-1 through the existing mirror connection while decoding screen data normally. The same topology on Windows is useful for baseline tests and debugging, but not a prerequisite or final goal. First test whether existing MIDI routing software suffices without conflicting endpoint ownership.

If implementing in Screen Mirror: optional disabled-by-default MIDI Thru, external source selector, shared OP-1 transport ownership, serialized outbound messages, preserved channel/values, no automatic echo, explicit clock/transport opt-in, arbitrary controller SysEx excluded by default, stable identity/reconnect handling, bounded queues and note-release/panic handling. Mirror protocol messages remain isolated. Reuse existing application architecture; no separate process competing for the same MIDI endpoint. Keep I/O and parsing off UI/audio-critical threads as applicable. Apply the same timing, stress and regression criteria to this topology.

A commercial multi-bus router such as CME H2MIDI Pro may also connect two devices and provide a client-side path to Android/PC. Verify actual routing, USB identity assumptions, sustained SysEx throughput, power and portability before recommending purchase. Manufacturer SysEx support alone does not demonstrate mirror compatibility.

## 10. Deliverables and sequencing for Claude

1. **Discovery first:** repository-specific report, controller evidence, baseline, and minimal test plan. Surface unknowns and effort estimates before substantive changes.
2. **Feasibility:** Android peripheral-mode proof, Bifrost direct transmit proof, and hub enumeration diagnostics. Begin with the smallest independent tests; retain working firmware and rollback checkpoints.
3. **Host stack:** single keyboard behind hub, then two independently managed MIDI devices. Commit/test in small reviewable increments.
4. **Mirror integration:** targeted host MIDI routing, Android transport, bounded scheduling and independent reconnects.
5. **Validation and documentation:** measured end-to-end results, known supported hub/cable/device/power configurations, limitations and troubleshooting for both host topologies. Record deviations and unresolved blockers.

Do not start with a wholesale TinyUSB port, EP-136 firmware disassembly, a new application, or a full firmware rewrite. If evidence establishes a blocking hardware limitation, report it rather than trying to satisfy the architecture by assumption. The final choice of fallback or larger architectural work belongs to the project owner after reviewing the findings.

## 11. References and evidence status

- [Opus USB host release announcement, OP Forums](https://op-forums.com/t/opus-a-mod-suite-for-the-original-op-1-246/32014/202) — upstream single-device host behavior and stated lack of hub support. Local Bifrost derives from Opus per project owner; exact implementation not inspected here.
- [TinyUSB project](https://github.com/hathach/tinyusb), [host architecture](https://github.com/hathach/tinyusb/blob/master/docs/reference/architecture.rst), [host class configuration](https://docs.tinyusb.org/en/latest/reference/class/host.html), [MIDI class documentation](https://docs.tinyusb.org/en/latest/reference/class/midi.html) — reference for hub/device lifecycle and MIDI class support. Pin and verify a suitable revision.
- [Android Open Source Project: MIDI](https://source.android.com/docs/core/audio/midi), [Android MIDI API](https://developer.android.com/reference/android/media/midi/package-summary), [MidiManager](https://developer.android.com/reference/android/media/midi/MidiManager) — documented USB peripheral/host transports and application APIs, not proof of the target phone's exact behavior.
- [EP-136 hardware guide](https://teenage.engineering/guides/ep-136/hardware-overview), [technical specifications](https://teenage.engineering/guides/ep-136/tech-specs), [firmware downloads](https://teenage.engineering/downloads/ep-136) — published capabilities and legitimate firmware source; multi-device host capability remains unverified.
- [CME H2MIDI Pro](https://www.cme-pro.com/h2midi-pro/) — optional external router candidate; not tested with Screen Mirror.
- [USB-IF document library](https://www.usb.org/documents) — consult applicable USB 2.0 hub, host and MIDI 1.0 class specifications, plus the actual OP-1 controller's reference manual/errata identified in Phase A.

**Specification limitations:** This revision incorporates the project owner's stated priorities and the existing specification. It has not been validated against local source code, firmware binaries, or hardware. OP-1 controller capabilities, local hub implementation, mirror wire protocol and Android peripheral behavior remain discovery items. EP-136 hosting is a hypothesis. Proposed scope and timing targets are engineering defaults subject to measured constraints and project-owner review.
