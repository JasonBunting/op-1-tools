# R246 L1 hardware comparison

Prepared 2026-12-04. Revised 2026-12-04. Status: **emulator L1 comparison complete; physical OP-1 untouched**. The user supplied an emulator dump and explicitly does not want to replace the firmware on their device. The physical-device sequence below is retained as a historical prepared plan, not a required step for this comparison.

## Emulator comparison completed 2026-12-04

- Emulator input: `D:\src\op-1\op1emu-data\l1dump-r246\`, with `l1_inst_a.bin` at `0xFFA00000` (32 KB) and `l1_inst_b.bin` at `0xFFA08000` (16 KB). The address map is corroborated by the emulator data set's `tools/verify_l1.py`.
- Offline input: `D:\src\op-1\my repos\OP1-r246\l1_code_ffa00000_decrypted.bin`, recovered from stock `op1_246.op1` (identity and hashes below).
- Run `python research\r246-l1\r246-compare-l1.py D:\src\op-1\my repos\OP1-r246\l1_code_ffa00000_decrypted.bin D:\src\op-1\op1emu-data\l1dump-r246 D:\src\op-1\my repos\OP1-r246\emulator_l1_comparison.json` from `D:\src\op-1-tools`.
- Result: all **49,076 / 49,076** comparable instruction bytes match at `0xFFA00000..0xFFA0BFB4`; zero differing ranges. The remaining 76 bytes of the 48 KB emulator L1 instruction bank image are zero and have no offline counterpart. Combined emulator bank SHA-256: `BB81AB014A0808D023F2BB56563AFA1D48B99D745422E8707AA323156F9C1630`.
- This independently corroborates the *bytes* of the offline L1 XTEA recovery against the supplied emulator runtime. The dump is not a physical-device capture, and the raw bank files carry no capture CRC or chain-of-custody proof. No claim about the physical unit's current firmware follows from this comparison.
- The emulator L1 data banks also expose four dispatch-table targets at `0xFF802DEC..0xFF802DF8`; see the dated entry in `r246-rea-capability-review.md` and the revised function map.

## Identified inputs

- Stock image: `D:\src\op-1\my repos\OP1-r246\og-firmware\op1_246.op1`, SHA-256 `C5315218F825F143B415CA554516541898ABEE843D3A236DF0B54C04E1FB13A9`.
- Prepared dumper update: `D:\src\op-1\my repos\OP1-r246\capture\op1dump-r246.op1`, SHA-256 `EB6A157A96F9C1E2E15C7F5699B99F282B68A9CB6108F43B90F3AD9057C11E5D`.
- USB carrier: `D:\src\op-1\my repos\OP1-r246\capture\L1DUMP.BIN`, 256 KB.
- Offline L1 reference: `D:\src\op-1\my repos\OP1-r246\l1_code_ffa00000_decrypted.bin`, `0xBFB4` bytes, SHA-256 `FD7432EFAF5AB20F32928881DAAD1D932EA66AF2D6771B89960055C9B6A1FDBE`.

The dumper build used the SDK's `recipes/op1dump.json` and `features/l1dump` 0.1.3 from a temporary source copy. The update has the same 117 archive member names as stock; `te-boot.ldr` is byte-identical, and only `OP1_vdk.ldr` differs. It has **not** been installed on an OP-1. SDK instructions are in `D:\src\op-1\my repos\op1-sdk\features\l1dump\README.md`; its `tools/flash.py` is macOS-specific, so use Windows volume checks and safe eject instead.

## Historical prepared device sequence (not requested)

1. Connect the OP-1 by USB and enter normal disk mode. Verify the mounted volume has the usual `album`, `drum`, `synth`, and `tape` folders. Copy `L1DUMP.BIN` to the disk root, safely eject, and leave that carrier in place.
2. Power off. Hold **COM** while switching on and select **Firmware Upload**. Verify that the newly mounted `OP-1` volume is the small te-boot RAM disk and does **not** contain the normal user folders. Only after explicit approval for the firmware installation, copy `op1dump-r246.op1` to this upload volume and safely eject it. Wait for the OP-1 to report completion.
3. Restart. When the status shows `L1D WAIT`, press **shift + speech** once to capture. The SDK says this triggers the DTEST read of L1 instruction SRAM and arms the USB carrier replacement. Enter normal disk mode and copy `L1DUMP.BIN` back to `D:\src\op-1\my repos\OP1-r246\capture\received\L1DUMP.BIN`. If the copied file still starts with `OP1DMPY1` instead of `OP1D`, remount/replug and retry; the host may have served a cached copy.
4. Run `python D:\src\op-1\my repos\op1-sdk\tools\l1dump_rx.py extract D:\src\op-1\my repos\OP1-r246\capture\received\L1DUMP.BIN D:\src\op-1\my repos\OP1-r246\capture\received\regions`. This checks the image and each region's CRC and writes `l1i.bin`, `l1a.bin`, `l1b.bin`, `scrp.bin`, and `layout.json` outside this repository.
5. Run `python research\r246-l1\r246-compare-l1.py D:\src\op-1\my repos\OP1-r246\l1_code_ffa00000_decrypted.bin D:\src\op-1\my repos\OP1-r246\capture\received\L1DUMP.BIN D:\src\op-1\my repos\OP1-r246\capture\received\r246_l1_hardware_comparison.json` from `D:\src\op-1-tools`. It checks the first `0xBFB4` L1I bytes and reports exact difference ranges; the 76-byte remainder of the 48 KB hardware region has no offline package counterpart. Investigate any differences before claiming runtime identity.
6. Restore the original `op1_246.op1` through the same **Firmware Upload** mode if the dumper image was installed and the user wants the stock firmware back. Verify normal boot afterward.

The first OP-1 hardware test of an older l1dump implementation hung because it read instruction SRAM with normal `memcpy`. The current feature reads L1I through DTEST and was documented as device-verified by the SDK authors. This prepared package has not itself been tested on this device. Firmware flashing is a device operation and should follow explicit review of the exact update above.

## Evidence to record after capture

Record the device identity and pre/post firmware display, bootloader version if visible, the update and received-file SHA-256 hashes, `layout.json` region addresses/sizes/CRCs, the L1I and offline hashes, exact differing ranges, observed status/USB behavior, and whether stock firmware was restored. Append a dated verified finding or revision to `research/r246-l1/r246-rea-capability-review.md`. Keep all captured firmware bytes in `D:\src\op-1\my repos\OP1-r246`, outside this repository.
