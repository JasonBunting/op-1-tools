/* Norn's particle noise filters on the Blackfin: pt_ring_c and pt_lowpass_c in pt_dsp.h, the same bits.
 *   void pt_ring(pt_part *p, int32_t *acc, int n)       18 instructions a sample
 *   void pt_lowpass(pt_part *p, int32_t *buf, int n)    22
 * n >= 1. One filter (pt_part: s1, s2, then the halves gh, rg, g, gs, rs) over n samples, its states and
 * coefficients held in registers.
 *   pt_ring:    t = (r + g) s1 + s2;  bp = s1 - g h t;  acc[j] += bp;  s1 = 2 bp - s1;  s2 += g (2 bp)
 *   pt_lowpass: t = (r + g) s1 + s2 - (buf[j] >> 2);  bp, s1 the same;  w = g (2 bp);  buf[j] = s2 + (w >> 1);  s2 += w
 * A 32 x 16 product, as md_modes.S makes it: A1 takes the coefficient times the low half (unsigned, the (M) mode),
 * A0 times the high half (both integer, IS); A1 >>> 16 added to A0 is (x c) >> 16 exactly. Then the coefficient's
 * shift. Every add and shift saturates (as the C), at no cost: the 32-bit forms take the same cycle.
 * Registers in the loops: R0 s1, R1 s2, R2 rg | gh, R3 g, R4 rs, R5 gs, R6 t / bp / 2 bp / w, R7 acc[j] / buf[j];
 * I1 acc / buf.
 * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

    .text
    .align 4
    .global _pt_ring
    .type _pt_ring, STT_FUNC
_pt_ring:
    [--SP] = (R7:4);
    [--SP] = LC0;
    [--SP] = LT0;
    [--SP] = LB0;
    P0 = R0;                                /* the filter */
    I1 = R1;                                /* acc */
    P1 = R2;                                /* n */
    R0 = [P0];                              /* s1 */
    R1 = [P0 + 4];                          /* s2 */
    R2 = [P0 + 8];                          /* rg | gh */
    R3 = [P0 + 12];                         /* gs | g */
    R4 = W[P0 + 16] (X);                    /* rs */
    R5 = R3 >>> 16;                         /* gs */
    LSETUP (.Lr_start, .Lr_end) LC0 = P1;
.Lr_start:
    A1 = R2.H * R0.L (M), A0 = R2.H * R0.H (IS) || R7 = [I1] || NOP;    /* (r + g) s1; acc[j] */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);
    R6 = R6 + R1 (S);                                                   /* t */
    A1 = R2.L * R6.L (M), A0 = R2.L * R6.H (IS);                        /* g h t */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R5.L (S);
    R6 = R0 - R6 (S);                                                   /* bp */
    R7 = R7 + R6 (S);                                                   /* acc[j] += bp */
    R6 = R6 + R6 (S);                                                   /* 2 bp */
    R0 = R6 - R0 (S);                                                   /* s1 = 2 bp - s1 */
    A1 = R3.L * R6.L (M), A0 = R3.L * R6.H (IS);                        /* g (2 bp) */
    A1 = A1 >>> 16 || [I1++] = R7 || NOP;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R5.L (S);
.Lr_end:
    R1 = R1 + R6 (S);                                                   /* s2 += */
    [P0] = R0;
    [P0 + 4] = R1;
    LB0 = [SP++];
    LT0 = [SP++];
    LC0 = [SP++];
    (R7:4) = [SP++];
    RTS;
    .size _pt_ring, .-_pt_ring

    .align 4
    .global _pt_lowpass
    .type _pt_lowpass, STT_FUNC
_pt_lowpass:
    [--SP] = (R7:4);
    [--SP] = LC0;
    [--SP] = LT0;
    [--SP] = LB0;
    P0 = R0;
    I1 = R1;                                /* buf */
    P1 = R2;
    R0 = [P0];
    R1 = [P0 + 4];
    R2 = [P0 + 8];
    R3 = [P0 + 12];
    R4 = W[P0 + 16] (X);
    R5 = R3 >>> 16;
    LSETUP (.Ll_start, .Ll_end) LC0 = P1;
.Ll_start:
    A1 = R2.H * R0.L (M), A0 = R2.H * R0.H (IS) || R7 = [I1] || NOP;    /* (r + g) s1; buf[j] */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R4.L (S);
    R6 = R6 + R1 (S);
    R7 >>>= 2;                                                          /* the sum, Q24 -> Q22 */
    R6 = R6 - R7 (S);                                                   /* t */
    A1 = R2.L * R6.L (M), A0 = R2.L * R6.H (IS);                        /* g h t */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R5.L (S);
    R6 = R0 - R6 (S);                                                   /* bp */
    R6 = R6 + R6 (S);                                                   /* 2 bp */
    R0 = R6 - R0 (S);                                                   /* s1 */
    A1 = R3.L * R6.L (M), A0 = R3.L * R6.H (IS);                        /* w = g (2 bp) */
    A1 = A1 >>> 16;
    R6 = (A0 += A1);
    R6 = ASHIFT R6 BY R5.L (S);
    R7 = R6 >>> 1;
    R7 = R7 + R1 (S);                                                   /* lp = s2 + w / 2 */
    R1 = R1 + R6 (S);                                                   /* s2 += w */
.Ll_end:
    [I1++] = R7;
    [P0] = R0;
    [P0 + 4] = R1;
    LB0 = [SP++];
    LT0 = [SP++];
    LC0 = [SP++];
    (R7:4) = [SP++];
    RTS;
    .size _pt_lowpass, .-_pt_lowpass
