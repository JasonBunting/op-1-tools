/* Norn's harmonic model on the Blackfin: hm_harm_c in hm_dsp.h, the same bits, 4 cycles a harmonic a sample and
 * about 45 a sample besides.
 *   void hm_harm(hm_run *r)
 * r: ph, inc, out, am, tab, og, nh, n (eight words). For each of n samples: the phase moves on, the sine of its
 * half-angle (a line between the quarter table's points) squared is D, and nh harmonics come from D by Reinsch's
 * recurrence, one form for each half of the cycle (see hm_harm_c). A harmonic c is Q30 and is used as its high half;
 * R5 holds D's 15 bits in its high half and the harmonic's level in its low half, so one instruction does both
 * multiplies: level x harmonic into the sum (A0, 40 bits) and D x harmonic (A1, into R7), and loads the next level
 * (which is why am has one more entry than nh). D x harmonic is shifted to Q30 by R4 (-27 .. 3).
 * Registers in the loops: R0 c, R1 d or e, R2 the phase, R3 og, R4 the shift, R5 D | level, R6 2^30, R7 D c;
 * I0 the levels, I1 out, P4 inc, P3 am, P1 tab, P2 nh.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

    .text
    .align 4
    .global _hm_harm
    .type _hm_harm, STT_FUNC
_hm_harm:
    [--SP] = (R7:4, P5:3);
    [--SP] = LC0;
    [--SP] = LT0;
    [--SP] = LB0;
    [--SP] = LC1;
    [--SP] = LT1;
    [--SP] = LB1;
    P0 = R0;
    R6 = 1;
    R6 <<= 30;
    R2 = [P0];                              /* ph */
    P4 = [P0 + 4];                          /* inc */
    R0 = [P0 + 8];                          /* out */
    I1 = R0;
    P3 = [P0 + 12];                         /* am */
    P1 = [P0 + 16];                         /* tab */
    R3 = [P0 + 20];                         /* og */
    P2 = [P0 + 24];                         /* nh */
    P5 = [P0 + 28];                         /* n */
    LSETUP (.Ls_start, .Ls_end) LC1 = P5;
.Ls_start:
    R7 = [P4++];
    R2 = R2 + R7;                           /* ph += inc */
    R1 = R2 << 1;
    BITTGL (R1, 31);
    R1 >>>= 2;
    R1 = ABS R1;                            /* hp: half the phase from the middle of its half cycle, 0 .. 2^29 */
    R0 = R1 >> 19;
    P5 = R0;
    P5 = P1 + (P5 << 1);
    R1 <<= 13;
    R1 >>= 17;                              /* the 15 bits under the table's index */
    R7 = W[P5++] (X);                       /* a */
    R0 = W[P5] (X);                         /* b */
    R0 = R0 - R7;
    R0 = R0.L * R1.L (IS);
    R0 >>>= 10;                             /* f: the line's rise, 5 bits more */
    R1 = R7.L * R0.L (IS);
    R1 >>>= 4;                              /* 2 a f / 32 */
    R7 = R7.L * R7.L (IS);                  /* a^2 */
    R0 = R0.L * R0.L (IS);
    R0 >>>= 10;                             /* (f / 32)^2 */
    R7 = R7 + R1;
    R7 = R7 + R0;                           /* D = (a + f / 32)^2, Q28 (under 2^29) */
    R4.L = SIGNBITS R7;                     /* 31 - D's length in bits */
    R5 = LSHIFT R7 BY R4.L;                 /* D's top bit at bit 30: its 15 bits in the high half */
    R4 = -R4;
    R4 += 4;                                /* the shift for D16 x c16 to Q30 (its low half is all that is read) */
    R7 <<= 1;                               /* D / 2, Q30 */
    I0 = P3;
    A0 = 0 || R5.L = W[I0++] || NOP;        /* the first level */
    CC = BITTST (R2, 31);
    IF CC JUMP .Lneg;
    R1 = -R7;                               /* d */
    R0 = R6 + R1;                           /* c[1] = 1 - D / 2 */
    LSETUP (.Lp_start, .Lp_end) LC0 = P2;
.Lp_start:
    R7 = (A1 = R0.H * R5.H), A0 += R0.H * R5.L (IS) || R5.L = W[I0++] || NOP;
    R7 = ASHIFT R7 BY R4.L;
    R1 = R1 - R7;                           /* d -= D c */
.Lp_end:
    R0 = R0 + R1;                           /* c += d */
    JUMP .Lout;
.Lneg:
    R1 = R7;                                /* e */
    R0 = R1 - R6;                           /* c[1] = D / 2 - 1 */
    LSETUP (.Ln_start, .Ln_end) LC0 = P2;
.Ln_start:
    R7 = (A1 = R0.H * R5.H), A0 += R0.H * R5.L (IS) || R5.L = W[I0++] || NOP;
    R7 = ASHIFT R7 BY R4.L;
    R1 = R7 - R1;                           /* e = D c - e */
.Ln_end:
    R0 = R1 - R0;                           /* c = e - c */
.Lout:
    R7 = A0.w;
    R7 >>>= 15;
    R7 = R7.L * R3.L (IS);
    R7 >>>= 14;
.Ls_end:
    W[I1++] = R7.L;
    [P0] = R2;
    [P0 + 4] = P4;
    R0 = I1;
    [P0 + 8] = R0;
    LB1 = [SP++];
    LT1 = [SP++];
    LC1 = [SP++];
    LB0 = [SP++];
    LT0 = [SP++];
    LC0 = [SP++];
    (R7:4, P5:3) = [SP++];
    RTS;
    .size _hm_harm, .-_hm_harm
