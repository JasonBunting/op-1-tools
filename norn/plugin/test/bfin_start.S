/* Bare-metal start for Norn's Blackfin tests (md_asm_test.c) on a simulator: call main, exit with its result, and
 * bf_write(buf, len) to stdout, through libgloss's EXCPT 0 calls (P0 = 1 exit, 5 write; arguments in a block at R0).
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

    .text
    .global __start
__start:
    SP += -12;
    CALL _main;
    SP += -16;
    [SP] = R0;                              /* exit(status) */
    R0 = SP;
    P0 = 1;
    EXCPT 0;
1:  JUMP 1b;

    .global _bf_write
_bf_write:                                  /* R0 = buf, R1 = len */
    SP += -16;
    R2 = 1;                                 /* stdout */
    [SP] = R2;
    [SP + 4] = R0;
    [SP + 8] = R1;
    R0 = SP;
    P0 = 5;
    EXCPT 0;
    SP += 16;
    RTS;
