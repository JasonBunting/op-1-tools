/* Norn's modal resonators on the Blackfin: md_modes_c in md_dsp.h, the same bits, 13 cycles a mode a sample (14
 * while the strike's input runs).
 *   void md_modes(md_mode *md, const int32_t *xx, int32_t *acc, int n)
 * For each mode that is on (24 of them, 24 bytes each: bp, lp, nd, then the halves mf, ga, nmf, on, sv, pad), n
 * samples with its states and coefficients held in registers; each sample's bp is added to acc[]. xx = 0: no input
 * (the strike is over), one multiply fewer.
 * A 32 x 16 product: A1 takes the coefficient times the low half (unsigned, the (M) mode), A0 times the high half
 * (both integer, IS); A1 >>> 16 added to A0 is (x c) >> 16 exactly. bp x nd (32 bits) takes one more, its high
 * half x nd's low half, into A1. v sums three products (two while the input is off).
 * Every add and the shift saturate (as md_modes_c), at no cost: the 32-bit forms take the same cycle.
 * Registers in the loop: R0 bp, R1 lp, R2 mf | ga, R3 nmf, R4 sv, R5 nd, R6 v / w, R7 xx[j] / acc[j]; I0 xx,
 * I1 acc.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

    .text
    .align 4
    .global _md_modes
    .type _md_modes, STT_FUNC
_md_modes:
    [--SP] = (R7:4, P5:3);
    [--SP] = LC0;
    [--SP] = LT0;
    [--SP] = LB0;
    R3 = [SP + 52];                         /* n: past the 4 arguments' 12 bytes, 7 + 3 saved registers */
    P5 = R0;                                /* the modes */
    P4 = R1;                                /* xx, or 0 */
    P3 = R2;                                /* acc */
    P1 = R3;
    P2 = 24;                                /* MD_MODES */
.Lmode:
    R0 = W[P5 + 18] (Z);                    /* on */
    CC = R0 == 0;
    IF CC JUMP .Lnext;
    R0 = [P5];                              /* bp */
    R1 = [P5 + 4];                          /* lp */
    R5 = [P5 + 8];                          /* nd */
    R2 = [P5 + 12];                         /* mf | ga */
    R3 = [P5 + 16];                         /* nmf | on */
    R4 = [P5 + 20];                         /* sv | pad */
    I1 = P3;
    CC = P4 == 0;
    IF CC JUMP .Lring;
    I0 = P4;
    LSETUP (.Le_start, .Le_end) LC0 = P1;
.Le_start:
    A1 = R3.L * R1.L (M), A0 = R3.L * R1.H (IS) || R7 = [I0++] || NOP;  /* -f lp; xx */
    A1 += R5.H * R0.L (M), A0 += R5.H * R0.H (IS);                      /* -d bp: nd's high half */
    A1 += R0.H * R5.L (M, IS);                                          /* and its low half */
    A1 += R2.H * R7.L (M), A0 += R2.H * R7.H (IS) || R7 = [I1] || NOP;  /* ga xx; acc[j] */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);                                         /* v */
    R0 = R0 + R6 (S);                                                   /* bp += v */
    A1 = R2.L * R0.L (M), A0 = R2.L * R0.H (IS);                        /* f bp */
    R7 = R7 + R0 (S);                                                   /* acc[j] += bp */
    A1 = A1 >>> 16 || [I1++] = R7 || NOP;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);                                         /* w */
.Le_end:
    R1 = R1 + R6 (S);                                                   /* lp += w */
    JUMP .Lstore;
.Lring:
    LSETUP (.Lr_start, .Lr_end) LC0 = P1;
.Lr_start:
    A1 = R3.L * R1.L (M), A0 = R3.L * R1.H (IS) || R7 = [I1] || NOP;   /* -f lp; acc[j] */
    A1 += R5.H * R0.L (M), A0 += R5.H * R0.H (IS);                      /* -d bp: nd's high half */
    A1 += R0.H * R5.L (M, IS);                                          /* and its low half */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);                                         /* v */
    R0 = R0 + R6 (S);                                                   /* bp += v */
    A1 = R2.L * R0.L (M), A0 = R2.L * R0.H (IS);                        /* f bp */
    R7 = R7 + R0 (S);                                                   /* acc[j] += bp */
    A1 = A1 >>> 16 || [I1++] = R7 || NOP;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);                                         /* w */
.Lr_end:
    R1 = R1 + R6 (S);                                                   /* lp += w */
.Lstore:
    [P5] = R0;
    [P5 + 4] = R1;
.Lnext:
    P5 += 24;
    P2 += -1;
    CC = P2 == 0;
    IF !CC JUMP .Lmode;
    LB0 = [SP++];
    LT0 = [SP++];
    LC0 = [SP++];
    (R7:4, P5:3) = [SP++];
    RTS;
    .size _md_modes, .-_md_modes
