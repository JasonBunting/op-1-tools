# R246 L1 candidate function map

Generated from the stock R246 offline L1 recovery, emulator dispatch-table evidence,
and `research/r246-l1/r246-l1-index.py`.
This is a complete listing of the **current evidence-backed entry candidates**,
not proof that every function has been found or that each walk extent is a function end.
See `research/r246-l1/r246-rea-capability-review.md` for firmware identity, methods, and limitations.

- L1 range: `0xffa00000..0xffa0bfb4` (49,076 bytes).
- Evidence-backed entry candidates: 154; direct CALL sites: 190;
  locally resolved register CALL sites: 223.
- SDRAM pointer words: 26; decrypted L1-data pointer words: 9.
- Emulator L1 dispatch-table pointer words: 4.
- Anchored control-flow reachability: 47,446 bytes;
  1,630 bytes remain unclassified.

| Entry | Source annotation | Evidence | Walk bytes | Walk extent | Direct / resolved / unresolved calls |
| --- | --- | --- | ---: | --- | ---: |
| `0xffa00000` |  | boot_entry, decrypted_L1_data_pointer_target | 148 | `0xffa00094` | 1 / 1 / 0 |
| `0xffa00094` |  | boot_installed_interrupt_entry | 52 | `0xffa000c8` | 0 / 3 / 0 |
| `0xffa000c8` |  | decrypted_L1_data_pointer_target | 58 | `0xffa00102` | 1 / 0 / 0 |
| `0xffa00102` |  | direct_call_target | 48 | `0xffa00132` | 1 / 0 / 1 |
| `0xffa00134` |  | direct_call_target | 170 | `0xffa001de` | 3 / 0 / 0 |
| `0xffa001e4` |  | LINK_prologue | 400 | `0xffa00374` | 0 / 0 / 0 |
| `0xffa00374` |  | LINK_prologue, direct_call_target | 264 | `0xffa0047c` | 0 / 4 / 0 |
| `0xffa0047c` |  | LINK_prologue | 274 | `0xffa0058e` | 0 / 0 / 1 |
| `0xffa005d4` |  | direct_call_target | 176 | `0xffa00684` | 0 / 0 / 0 |
| `0xffa00684` |  | LINK_prologue, direct_call_target | 790 | `0xffa0099c` | 0 / 2 / 3 |
| `0xffa009a0` |  | LINK_prologue, direct_call_target | 1196 | `0xffa00e4c` | 0 / 7 / 4 |
| `0xffa00e50` |  | LINK_prologue, direct_call_target | 2454 | `0xffa017ea` | 2 / 11 / 1 |
| `0xffa017ec` |  | LINK_prologue, direct_call_target | 6372 | `0xffa030ee` | 11 / 42 / 11 |
| `0xffa030f0` |  | LINK_prologue, SDRAM_pointer_target, direct_call_target | 1204 | `0xffa035a4` | 0 / 4 / 0 |
| `0xffa035a4` |  | SDRAM_pointer_target | 6 | `0xffa035aa` | 1 / 0 / 0 |
| `0xffa0367e` |  | LINK_prologue | 68 | `0xffa036c4` | 0 / 1 / 0 |
| `0xffa036c4` |  | LINK_prologue, direct_call_target | 206 | `0xffa03792` | 0 / 1 / 1 |
| `0xffa03794` |  | LINK_prologue | 230 | `0xffa0387a` | 0 / 1 / 0 |
| `0xffa0387c` |  | LINK_prologue | 464 | `0xffa03a5e` | 0 / 2 / 2 |
| `0xffa038d8` |  | SDRAM_pointer_target | 16 | `0xffa038e8` | 0 / 0 / 0 |
| `0xffa03a5e` |  | SDRAM_pointer_target | 320 | `0xffa03b9e` | 0 / 4 / 0 |
| `0xffa03b9e` |  | SDRAM_pointer_target | 16 | `0xffa03bae` | 0 / 0 / 0 |
| `0xffa03bb4` |  | LINK_prologue | 610 | `0xffa03e18` | 0 / 4 / 3 |
| `0xffa03e1a` |  | stored_callback_pointer_at_0xFFA04024 | 4 | `0xffa03e1e` | 0 / 0 / 0 |
| `0xffa03e1e` |  | LINK_prologue | 678 | `0xffa040c6` | 0 / 13 / 1 |
| `0xffa040c8` |  | LINK_prologue, direct_call_target | 278 | `0xffa041de` | 0 / 1 / 0 |
| `0xffa041e0` |  | LINK_prologue | 28 | `0xffa041fc` | 1 / 0 / 0 |
| `0xffa04280` |  | direct_call_target | 1412 | `0xffa04804` | 0 / 0 / 0 |
| `0xffa04804` | AUDIO_CB / AUDIO_CB_FN | LINK_prologue | 520 | `0xffa04a0e` | 2 / 14 / 0 |
| `0xffa04a10` |  | LINK_prologue | 52 | `0xffa04a44` | 0 / 2 / 0 |
| `0xffa04a44` |  | LINK_prologue | 324 | `0xffa04b88` | 0 / 3 / 0 |
| `0xffa04b88` |  | LINK_prologue, SDRAM_pointer_target | 1682 | `0xffa0521a` | 0 / 1 / 0 |
| `0xffa05380` |  | direct_call_target | 562 | `0xffa055b4` | 0 / 0 / 0 |
| `0xffa055b4` |  | LINK_prologue | 500 | `0xffa057aa` | 3 / 3 / 0 |
| `0xffa057b0` |  | LINK_prologue | 2504 | `0xffa06194` | 0 / 1 / 0 |
| `0xffa06194` |  | LINK_prologue, direct_call_target | 178 | `0xffa06246` | 0 / 0 / 0 |
| `0xffa06248` |  | LINK_prologue, direct_call_target | 230 | `0xffa06330` | 0 / 2 / 0 |
| `0xffa06334` | REC_STOCK | LINK_prologue, direct_call_target | 1138 | `0xffa067a8` | 1 / 8 / 0 |
| `0xffa067a8` |  | LINK_prologue, direct_call_target | 4416 | `0xffa0791a` | 1 / 17 / 0 |
| `0xffa0791c` |  | LINK_prologue | 84 | `0xffa07970` | 1 / 0 / 0 |
| `0xffa07970` |  | LINK_prologue | 250 | `0xffa07a6c` | 0 / 3 / 0 |
| `0xffa07a6c` |  | LINK_prologue | 724 | `0xffa07d42` | 1 / 1 / 0 |
| `0xffa07d44` |  | LINK_prologue | 598 | `0xffa07fa0` | 2 / 6 / 0 |
| `0xffa07fa0` |  | LINK_prologue | 922 | `0xffa0833e` | 1 / 2 / 0 |
| `0xffa08340` |  | LINK_prologue | 300 | `0xffa0846c` | 0 / 1 / 0 |
| `0xffa0846c` |  | LINK_prologue | 680 | `0xffa08718` | 1 / 6 / 0 |
| `0xffa08718` |  | direct_call_target | 562 | `0xffa0894c` | 0 / 0 / 0 |
| `0xffa0894c` | GLYPH | LINK_prologue | 506 | `0xffa08b46` | 3 / 3 / 0 |
| `0xffa08b48` |  | LINK_prologue | 208 | `0xffa08c18` | 0 / 1 / 1 |
| `0xffa08c1c` |  | LINK_prologue | 724 | `0xffa08ef4` | 0 / 10 / 2 |
| `0xffa08efc` |  | LINK_prologue | 874 | `0xffa09274` | 0 / 9 / 2 |
| `0xffa092e0` |  | boot_installed_interrupt_entry | 104 | `0xffa09384` | 0 / 1 / 0 |
| `0xffa0933c` |  | LINK_prologue | 134 | `0xffa093ce` | 1 / 4 / 0 |
| `0xffa093d0` |  | direct_call_target | 172 | `0xffa095e6` | 0 / 0 / 0 |
| `0xffa0941c` |  | LINK_prologue | 226 | `0xffa095f0` | 1 / 0 / 0 |
| `0xffa094c4` |  | LINK_prologue | 220 | `0xffa095fa` | 1 / 0 / 0 |
| `0xffa09596` |  | direct_call_target | 50 | `0xffa095c8` | 0 / 0 / 0 |
| `0xffa095fc` |  | direct_call_target | 524 | `0xffa09808` | 0 / 0 / 0 |
| `0xffa0980a` |  | LINK_prologue | 80 | `0xffa0985a` | 1 / 0 / 0 |
| `0xffa0985a` |  | direct_call_target | 216 | `0xffa09932` | 0 / 0 / 0 |
| `0xffa09934` |  | direct_call_target | 10 | `0xffa0993e` | 0 / 0 / 0 |
| `0xffa09940` |  | LINK_prologue, direct_call_target | 92 | `0xffa0999c` | 0 / 0 / 1 |
| `0xffa0999c` |  | LINK_prologue, direct_call_target | 52 | `0xffa099d0` | 0 / 2 / 0 |
| `0xffa099d0` |  | direct_call_target | 26 | `0xffa099ea` | 0 / 0 / 0 |
| `0xffa099ec` |  | direct_call_target | 14 | `0xffa099fa` | 0 / 0 / 0 |
| `0xffa099fc` |  | direct_call_target | 40 | `0xffa09a24` | 0 / 0 / 0 |
| `0xffa09a5e` |  | direct_call_target | 86 | `0xffa09ab4` | 0 / 0 / 0 |
| `0xffa09ab4` |  | direct_call_target | 72 | `0xffa09afc` | 0 / 0 / 0 |
| `0xffa09afc` |  | direct_call_target | 18 | `0xffa09b0e` | 0 / 0 / 0 |
| `0xffa09b10` |  | LINK_prologue, direct_call_target | 78 | `0xffa09b5e` | 0 / 0 / 1 |
| `0xffa09b60` |  | LINK_prologue, direct_call_target | 60 | `0xffa09b9c` | 0 / 0 / 1 |
| `0xffa09b9c` |  | LINK_prologue, direct_call_target | 62 | `0xffa09bda` | 1 / 0 / 0 |
| `0xffa09bdc` |  | LINK_prologue, direct_call_target | 94 | `0xffa09c3a` | 0 / 0 / 1 |
| `0xffa09c3c` |  | LINK_prologue, decrypted_L1_data_pointer_target, direct_call_target | 124 | `0xffa09cb8` | 0 / 0 / 1 |
| `0xffa09cb8` |  | LINK_prologue, decrypted_L1_data_pointer_target | 108 | `0xffa09d24` | 1 / 0 / 1 |
| `0xffa09d24` |  | decrypted_L1_data_pointer_target | 28 | `0xffa09d40` | 1 / 0 / 1 |
| `0xffa09d40` |  | decrypted_L1_data_pointer_target | 116 | `0xffa09da4` | 1 / 0 / 1 |
| `0xffa09da4` |  | decrypted_L1_data_pointer_target | 144 | `0xffa09ebc` | 1 / 0 / 0 |
| `0xffa09dee` |  | direct_call_target | 10 | `0xffa09df8` | 0 / 0 / 0 |
| `0xffa09ebc` |  | direct_call_target | 16 | `0xffa09ecc` | 0 / 0 / 0 |
| `0xffa09ecc` |  | decrypted_L1_data_pointer_target | 104 | `0xffa09ed4` | 1 / 0 / 1 |
| `0xffa09ed4` |  | direct_call_target | 2 | `0xffa09ed6` | 0 / 0 / 0 |
| `0xffa09ed6` |  | direct_call_target | 38 | `0xffa09efc` | 0 / 0 / 0 |
| `0xffa09efc` |  | direct_call_target | 66 | `0xffa09f3e` | 0 / 0 / 0 |
| `0xffa09f3e` |  | direct_call_target | 14 | `0xffa09f4c` | 0 / 0 / 0 |
| `0xffa09f4c` |  | LINK_prologue, decrypted_L1_data_pointer_target | 84 | `0xffa09fa0` | 0 / 0 / 1 |
| `0xffa09fa0` |  | direct_call_target | 110 | `0xffa0a00e` | 0 / 0 / 0 |
| `0xffa0a00e` |  | direct_call_target | 42 | `0xffa0a038` | 0 / 0 / 0 |
| `0xffa0a038` |  | direct_call_target | 142 | `0xffa0a0c6` | 0 / 0 / 0 |
| `0xffa0a110` |  | direct_call_target | 16 | `0xffa0a120` | 0 / 0 / 0 |
| `0xffa0a120` |  | LINK_prologue, direct_call_target | 22 | `0xffa0a136` | 0 / 1 / 0 |
| `0xffa0a138` |  | SDRAM_pointer_target | 120 | `0xffa0a1b0` | 0 / 0 / 0 |
| `0xffa0a1b0` |  | direct_call_target | 46 | `0xffa0a1de` | 0 / 0 / 0 |
| `0xffa0a1f8` |  | emulator_L1_dispatch_table_target | 70 | `0xffa0a23e` | 2 / 0 / 0 |
| `0xffa0a23e` |  | emulator_L1_dispatch_table_target | 132 | `0xffa0a2d4` | 2 / 0 / 0 |
| `0xffa0a248` |  | emulator_L1_dispatch_table_target | 132 | `0xffa0a2d4` | 2 / 0 / 0 |
| `0xffa0a252` |  | emulator_L1_dispatch_table_target | 130 | `0xffa0a2d4` | 2 / 0 / 0 |
| `0xffa0a2d4` |  | direct_call_target | 60 | `0xffa0a310` | 0 / 0 / 0 |
| `0xffa0a310` |  | direct_call_target | 66 | `0xffa0a352` | 0 / 0 / 0 |
| `0xffa0a354` |  | direct_call_target | 42 | `0xffa0a37e` | 0 / 0 / 0 |
| `0xffa0a380` |  | LINK_prologue, direct_call_target | 90 | `0xffa0a3da` | 1 / 1 / 0 |
| `0xffa0a3dc` |  | LINK_prologue, SDRAM_pointer_target | 82 | `0xffa0a42e` | 0 / 2 / 0 |
| `0xffa0a430` |  | LINK_prologue | 70 | `0xffa0a476` | 1 / 1 / 0 |
| `0xffa0a478` |  | LINK_prologue, direct_call_target | 142 | `0xffa0a506` | 1 / 0 / 0 |
| `0xffa0a508` |  | SDRAM_pointer_target | 6 | `0xffa0a50e` | 0 / 0 / 0 |
| `0xffa0a50e` |  | LINK_prologue | 40 | `0xffa0a536` | 2 / 0 / 0 |
| `0xffa0a538` |  | LINK_prologue, SDRAM_pointer_target | 200 | `0xffa0a600` | 3 / 0 / 0 |
| `0xffa0a600` |  | LINK_prologue | 434 | `0xffa0a7b2` | 9 / 3 / 1 |
| `0xffa0a7b4` |  | LINK_prologue | 40 | `0xffa0a7dc` | 1 / 0 / 0 |
| `0xffa0a7dc` |  | LINK_prologue | 50 | `0xffa0a80e` | 2 / 0 / 0 |
| `0xffa0a810` |  | LINK_prologue, direct_call_target | 116 | `0xffa0a884` | 3 / 0 / 0 |
| `0xffa0a884` |  | LINK_prologue | 158 | `0xffa0a922` | 6 / 0 / 0 |
| `0xffa0a924` |  | LINK_prologue | 148 | `0xffa0a9b8` | 3 / 0 / 0 |
| `0xffa0a9b8` |  | direct_call_target | 10 | `0xffa0a9c2` | 0 / 0 / 0 |
| `0xffa0a9c4` |  | stored_callback_pointer_at_0xFFA0AAD4 | 8 | `0xffa0a9cc` | 0 / 0 / 0 |
| `0xffa0a9cc` |  | LINK_prologue | 372 | `0xffa0ab40` | 2 / 4 / 0 |
| `0xffa0ab40` |  | LINK_prologue | 172 | `0xffa0abec` | 1 / 3 / 1 |
| `0xffa0abec` |  | direct_call_target | 10 | `0xffa0abf6` | 0 / 0 / 0 |
| `0xffa0abf8` |  | LINK_prologue | 158 | `0xffa0ac98` | 5 / 1 / 0 |
| `0xffa0ac98` |  | LINK_prologue | 232 | `0xffa0ad80` | 6 / 1 / 0 |
| `0xffa0ad80` |  | LINK_prologue | 394 | `0xffa0af0c` | 10 / 1 / 0 |
| `0xffa0af0c` |  | LINK_prologue, direct_call_target | 328 | `0xffa0b054` | 7 / 1 / 2 |
| `0xffa0b054` |  | LINK_prologue, direct_call_target | 234 | `0xffa0b144` | 3 / 1 / 0 |
| `0xffa0b144` |  | LINK_prologue | 310 | `0xffa0b27c` | 6 / 1 / 0 |
| `0xffa0b27c` |  | LINK_prologue, direct_call_target | 110 | `0xffa0b2ea` | 2 / 1 / 1 |
| `0xffa0b2ec` |  | LINK_prologue | 48 | `0xffa0b31c` | 1 / 0 / 1 |
| `0xffa0b31c` |  | LINK_prologue | 328 | `0xffa0b4dc` | 6 / 0 / 0 |
| `0xffa0b3e6` |  | SDRAM_pointer_target | 170 | `0xffa0b494` | 8 / 0 / 0 |
| `0xffa0b4dc` |  | SDRAM_pointer_target | 230 | `0xffa0b524` | 10 / 0 / 0 |
| `0xffa0b524` |  | SDRAM_pointer_target | 186 | `0xffa0b540` | 7 / 0 / 0 |
| `0xffa0b540` |  | SDRAM_pointer_target | 2 | `0xffa0b542` | 0 / 0 / 0 |
| `0xffa0b542` |  | SDRAM_pointer_target | 2 | `0xffa0b544` | 0 / 0 / 0 |
| `0xffa0b544` |  | SDRAM_pointer_target | 20 | `0xffa0b558` | 1 / 0 / 0 |
| `0xffa0b558` |  | SDRAM_pointer_target | 180 | `0xffa0b56e` | 8 / 0 / 0 |
| `0xffa0b56e` |  | SDRAM_pointer_target | 2 | `0xffa0b570` | 0 / 0 / 0 |
| `0xffa0b570` |  | LINK_prologue, direct_call_target | 112 | `0xffa0b5e2` | 2 / 0 / 1 |
| `0xffa0b5e4` |  | LINK_prologue | 112 | `0xffa0b654` | 1 / 0 / 0 |
| `0xffa0b654` |  | LINK_prologue | 112 | `0xffa0b6c4` | 1 / 0 / 0 |
| `0xffa0b6c4` |  | direct_call_target | 34 | `0xffa0b6e6` | 0 / 0 / 0 |
| `0xffa0b6e8` | SEM_PEND | LINK_prologue, direct_call_target | 640 | `0xffa0b96c` | 17 / 0 / 0 |
| `0xffa0b96c` | SEM_POST | LINK_prologue | 322 | `0xffa0baae` | 8 / 0 / 0 |
| `0xffa0bab0` |  | LINK_prologue | 110 | `0xffa0bb20` | 1 / 0 / 0 |
| `0xffa0bb20` |  | LINK_prologue | 142 | `0xffa0bbb0` | 2 / 0 / 1 |
| `0xffa0bbb0` |  | LINK_prologue | 154 | `0xffa0bc4c` | 3 / 0 / 0 |
| `0xffa0bc4c` |  | LINK_prologue | 222 | `0xffa0bd2a` | 1 / 0 / 0 |
| `0xffa0bd2c` |  | LINK_prologue | 252 | `0xffa0be28` | 7 / 0 / 0 |
| `0xffa0be28` |  | direct_call_target | 6 | `0xffa0be2e` | 0 / 0 / 0 |
| `0xffa0be2e` |  | LINK_prologue | 70 | `0xffa0be74` | 1 / 0 / 0 |
| `0xffa0be74` |  | direct_call_target | 2 | `0xffa0be76` | 0 / 0 / 0 |
| `0xffa0be76` |  | LINK_prologue | 54 | `0xffa0beac` | 1 / 0 / 0 |
| `0xffa0beb0` |  | direct_call_target | 70 | `0xffa0befc` | 0 / 0 / 0 |
| `0xffa0befc` |  | direct_call_target | 20 | `0xffa0bf10` | 0 / 0 / 0 |
| `0xffa0bf10` |  | SDRAM_pointer_target | 2 | `0xffa0bf12` | 0 / 0 / 0 |
| `0xffa0bf12` |  | LINK_prologue | 32 | `0xffa0bf32` | 1 / 0 / 0 |

## Additional plausible entries

These addresses follow returns or unconditional jumps and were not reached from the
evidence-backed anchors. Their body walks are **heuristics**, not confirmed functions:

| Entry | Walk bytes | Walk extent | Direct / resolved / unresolved calls |
| --- | ---: | --- | ---: |
| `0xffa001e0` | 4 | `0xffa001e4` | 0 / 0 / 0 |
| `0xffa00590` | 38 | `0xffa005b6` | 0 / 0 / 0 |
| `0xffa005b8` | 28 | `0xffa005d4` | 0 / 0 / 0 |
| `0xffa035ac` | 126 | `0xffa0362a` | 0 / 0 / 0 |
| `0xffa0362c` | 16 | `0xffa0363c` | 0 / 0 / 0 |
| `0xffa0363c` | 34 | `0xffa03646` | 0 / 0 / 0 |
| `0xffa03648` | 24 | `0xffa03660` | 0 / 0 / 0 |
| `0xffa03660` | 26 | `0xffa0367a` | 0 / 0 / 0 |
| `0xffa0367c` | 2 | `0xffa0367e` | 0 / 0 / 0 |
| `0xffa041de` | 2 | `0xffa041e0` | 0 / 0 / 0 |
| `0xffa041fc` | 42 | `0xffa04226` | 0 / 0 / 0 |
| `0xffa04226` | 10 | `0xffa04230` | 0 / 0 / 0 |
| `0xffa04230` | 74 | `0xffa0427a` | 0 / 0 / 0 |
| `0xffa0427a` | 6 | `0xffa04280` | 0 / 0 / 0 |
| `0xffa0521c` | 40 | `0xffa05244` | 0 / 0 / 0 |
| `0xffa05244` | 6 | `0xffa0524a` | 0 / 0 / 0 |
| `0xffa0524c` | 20 | `0xffa05260` | 0 / 0 / 0 |
| `0xffa05260` | 30 | `0xffa0527e` | 0 / 0 / 0 |
| `0xffa0527e` | 186 | `0xffa05338` | 0 / 0 / 0 |
| `0xffa05338` | 12 | `0xffa05344` | 0 / 0 / 0 |
| `0xffa05344` | 50 | `0xffa05376` | 0 / 0 / 0 |
| `0xffa05376` | 10 | `0xffa05380` | 0 / 0 / 0 |
| `0xffa08efa` | 2 | `0xffa08efc` | 0 / 0 / 0 |
| `0xffa09274` | 68 | `0xffa092b8` | 1 / 0 / 0 |
| `0xffa092b8` | 30 | `0xffa092d6` | 0 / 0 / 0 |
| `0xffa092d6` | 8 | `0xffa092de` | 0 / 0 / 0 |
| `0xffa09808` | 2 | `0xffa0980a` | 0 / 0 / 0 |
| `0xffa09a24` | 54 | `0xffa09a5a` | 0 / 0 / 0 |
| `0xffa09a5a` | 4 | `0xffa09a5e` | 0 / 0 / 0 |
| `0xffa09df8` | 196 | `0xffa09ebc` | 0 / 0 / 1 |
| `0xffa0a0c8` | 72 | `0xffa0a110` | 0 / 0 / 0 |
| `0xffa0a1e0` | 24 | `0xffa0a1f8` | 1 / 0 / 0 |
| `0xffa0bf34` | 52 | `0xffa0bf68` | 0 / 0 / 0 |
| `0xffa0bf68` | 90 | `0xffa0bfb0` | 0 / 0 / 0 |

The machine-readable edge and span details are in
`D:\src\op-1\my repos\OP1-r246\r246_l1_index.json`. Indirect dispatch and runtime state can
change this map; a physical hardware comparison has not been performed.
