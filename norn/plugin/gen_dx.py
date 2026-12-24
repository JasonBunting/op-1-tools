#!/usr/bin/env python3
"""Writes dx_tables.h for Norn's six-operator FM (dx_dsp.h): Plaits' three banks of 32 DX7 patches
(plaits/resources.cc syx_bank_0 .. 2; Emilie Gillet, MIT) unpacked as plaits/dsp/fm/patch.h does and worked out as far
as a note needs them (plaits/dsp/fm/dx_units.h, envelope.h's Set, lfo.h's Set, voice.h's Setup): each operator's
frequency ratio, envelope levels and increments, its scalings; the pitch envelope; the LFO; and the 32 algorithms
(plaits/dsp/fm/algorithms.cc) compiled into render calls as Algorithms<6>::Compile does. Also the output's soft clip.
    python norn/plugin/gen_dx.py [path to the eurorack checkout]    (writes dx_tables.h beside itself)
The checkout defaults to $MI, then D:/src/github/music production/eurorack, then its WSL path.
Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE)."""
import math
import os
import re
import struct
import sys

RATE = 88200.0          # the OP-1's voice rate
TICK = 32               # samples between envelope steps (dx_dsp.h DX_TICK)
NATIVE = 44100.0        # the DX7 envelope tables' rate (Plaits' "legacy sample rate")


def f32(x):
    return struct.unpack('f', struct.pack('f', x))[0]


def semitones_to_ratio(s):
    """stmlib's SemitonesToRatio: a semitone's fraction read in 256ths"""
    pitch = f32(f32(s) + 128.0)
    whole = int(pitch)
    return 2.0 ** ((whole - 128) / 12.0) * 2.0 ** (int(f32(pitch - whole) * 256.0) / 256.0 / 12.0)


def semitones_to_ratio_safe(s):
    scale = 1.0
    while s > 120.0:
        s -= 120.0
        scale *= 1024.0
    while s < -120.0:
        s += 120.0
        scale /= 1024.0
    return scale * semitones_to_ratio(s)


LUT_COARSE = [-12.0, 0.0, 12.0, 19.019550, 24.0, 27.863137, 31.019550, 33.688259, 36.0, 38.039100, 39.863137,
              41.513180, 43.019550, 44.405276, 45.688259, 46.882687, 48.0, 49.049554, 50.039100, 50.975130, 51.863137,
              52.707809, 53.513180, 54.282743, 55.019550, 55.726274, 56.405276, 57.058650, 57.688259, 58.295772,
              58.882687, 59.450356]
LUT_AMS = [0.0, 0.2588, 0.4274, 1.0]
LUT_PMS = [0.0, 0.0781250, 0.1562500, 0.2578125, 0.4296875, 0.7187500, 1.1953125, 2.0]
MIN_LFO = 0.005865


def operator_level(level):
    if level < 20:
        return (level * (36 - level)) >> 3 if level < 15 else 27 + level
    return level + 28


def pitch_env_level(level):
    l = (level - 50.0) / 32.0
    tail = max(abs(l + 0.02) - 1.0, 0.0)
    return l * (1.0 + tail * tail * 5.3056)


def op_env_inc(rate):
    r = (rate * 41) >> 6
    return float((4 + (r & 3)) << (2 + (r >> 2))) / float(1 << 24)


def pitch_env_inc(rate):
    r = rate * 0.01
    return (1.0 + 192.0 * r * (r * r * r * r + 0.3333)) / (21.3 * 44100.0)


def lfo_frequency(rate):
    r = 1 if rate == 0 else (rate * 165) >> 6
    r *= 11 if r < 160 else (11 + ((r - 160) >> 4))
    return r * MIN_LFO


def lfo_delay(delay):
    if delay == 0:
        return 100000.0, 100000.0
    d = 99 - delay
    d = (16 + (d & 15)) << (1 + (d >> 4))
    return d * MIN_LFO, max(0x80, d & 0xff80) * MIN_LFO


def unpack(data):
    p = {'op': []}
    for i in range(6):
        d = data[i * 17:i * 17 + 17]
        p['op'].append({
            'rate': [min(d[j] & 0x7f, 99) for j in range(4)],
            'level': [min(d[4 + j] & 0x7f, 99) for j in range(4)],
            'bp': min(d[8] & 0x7f, 99), 'ld': min(d[9] & 0x7f, 99), 'rd': min(d[10] & 0x7f, 99),
            'lc': d[11] & 3, 'rc': (d[11] >> 2) & 3,
            'rs': d[12] & 7, 'ams': d[13] & 3, 'vs': (d[13] >> 2) & 7, 'out': min(d[14] & 0x7f, 99),
            'mode': d[15] & 1, 'coarse': (d[15] >> 1) & 0x1f, 'fine': min(d[16] & 0x7f, 99),
            'detune': min((d[12] >> 3) & 0xf, 14)})
    p['prate'] = [min(data[102 + j] & 0x7f, 99) for j in range(4)]
    p['plevel'] = [min(data[106 + j] & 0x7f, 99) for j in range(4)]
    p['alg'] = data[110] & 0x1f
    p['fb'] = data[111] & 7
    p['reset'] = (data[111] >> 3) & 1
    p['lfo_rate'] = min(data[112] & 0x7f, 99)
    p['lfo_delay'] = min(data[113] & 0x7f, 99)
    p['pmd'] = min(data[114] & 0x7f, 99)
    p['amd'] = min(data[115] & 0x7f, 99)
    p['lfo_reset'] = data[116] & 1
    p['lfo_wave'] = min((data[116] >> 1) & 7, 5)
    p['pms'] = data[116] >> 4
    p['name'] = ''.join(chr(c & 0x7f) if 32 <= (c & 0x7f) < 127 else ' ' for c in data[118:128])
    return p


def mant_exp(x):
    """x = (m / 32768) * 2^e with m 32768 .. 65535; x <= 0 -> (32768, -100)"""
    if x <= 0.0:
        return 32768, -100
    m, e = math.frexp(x)                # x = m 2^e, m in [0.5, 1)
    mi = int(round(m * 65536.0))
    e -= 1
    if mi >= 65536:
        mi, e = 32768, e + 1
    return mi, max(-100, min(100, e))


def op_envelope(op):
    """OperatorEnvelope::Set: -> levels x 16, increments a 44.1 kHz sample"""
    glob = operator_level(op['out'])
    lev = []
    for i in range(4):
        s = (operator_level(op['level'][i]) & ~1) + glob - 133
        lev.append(0.125 * (0.5 if s < 1 else float(s)))
    inc = []
    for i in range(4):
        x = op_env_inc(op['rate'][i])
        a, b = lev[(i + 3) % 4], lev[i]
        if a == b:
            x *= 0.6
            if i == 0 and not op['level'][i]:
                x *= 20.0
        elif a < b:
            a, b = max(6.7, a), max(6.7, b)
            x = 1.0 if a == b else x * 7.2 / (b - a)
        else:
            x *= 1.0 / (a - b)
        inc.append(x)
    return [int(round(l * 16.0)) for l in lev], inc, glob


def pitch_envelope(p):
    lev = [pitch_env_level(l) for l in p['plevel']]
    inc = []
    for i in range(4):
        a, b = lev[(i + 3) % 4], lev[i]
        x = pitch_env_inc(p['prate'][i])
        if a != b:
            x *= 1.0 / abs(a - b)
        elif i != 3:
            x = 0.2
        inc.append(x)
    return lev, inc


def frequency_ratio(op):
    detune = 1.0 + 0.01 * op['fine'] if op['mode'] == 0 and op['fine'] else 1.0
    base = LUT_COARSE[op['coarse']] if op['mode'] == 0 else float((op['coarse'] & 3) * 100 + op['fine']) * 0.39864
    base += (op['detune'] - 7.0) * 0.015
    return semitones_to_ratio_safe(base) * detune


# ---- the algorithms (algorithms.cc), compiled as Algorithms<6>::Compile does
def MOD(n): return n << 4
def ADD(n): return n | 4
def OUT(n): return n
FB_SRC, FB_DST = 0x40, MOD(3)
FB = FB_SRC | FB_DST
NO_MOD, OUTPUT = MOD(0), ADD(0)
OPCODES = [
    [FB | OUT(1), MOD(1) | OUT(1), MOD(1) | OUT(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | OUT(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUT(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0)],
    [FB_DST | NO_MOD | OUT(1), MOD(1) | OUT(1), FB_SRC | MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [FB_DST | NO_MOD | OUT(1), FB_SRC | MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), MOD(1) | OUT(1), FB | ADD(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), MOD(1) | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), NO_MOD | ADD(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), NO_MOD | ADD(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), NO_MOD | ADD(1), MOD(1) | OUT(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), NO_MOD | ADD(1), MOD(1) | OUT(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUT(1), NO_MOD | OUT(2), MOD(2) | ADD(1), NO_MOD | ADD(1), MOD(1) | OUTPUT],
    [NO_MOD | OUT(1), MOD(1) | OUT(1), NO_MOD | OUT(2), MOD(2) | ADD(1), FB | ADD(1), MOD(1) | OUTPUT],
    [NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | OUT(1), FB | ADD(1), NO_MOD | ADD(1), MOD(1) | OUTPUT],
    [FB | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0), MOD(1) | ADD(0)],
    [NO_MOD | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), FB | OUT(1), MOD(1) | ADD(0), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | ADD(0), NO_MOD | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), MOD(1) | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, MOD(1) | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
    [FB | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0), NO_MOD | ADD(0)],
    [NO_MOD | OUT(1), NO_MOD | ADD(1), MOD(1) | OUTPUT, FB | OUT(1), MOD(1) | ADD(0), NO_MOD | ADD(0)],
    [NO_MOD | OUTPUT, FB | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0), NO_MOD | OUT(1), MOD(1) | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, NO_MOD | OUT(1), MOD(1) | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
    [NO_MOD | OUTPUT, FB | OUT(1), MOD(1) | OUT(1), MOD(1) | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
    [FB | OUT(1), MOD(1) | OUTPUT, NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
    [FB | OUTPUT, NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0), NO_MOD | ADD(0)],
]
RENDERERS = {(1, -2, False), (1, -2, True), (1, -1, False), (1, -1, True), (1, 0, False), (1, 0, True),
             (3, 2, True), (2, 1, True)}
DEST, SRC, SRC_FB, ADDF = 0x03, 0x30, 0x30, 0x04
K_PLAIN, K_EXT, K_FB, K_FB2, K_FB3 = 0, 1, 2, 3, 4


def compile_alg(ops):
    calls, i = [], 0
    while i < 6:
        opcode, n = ops[i], 1
        while i + n < 6:
            frm, to = ops[i + n - 1], (ops[i + n] & SRC) >> 4
            if (frm & ADDF) or (frm & DEST) != to:
                if to == (opcode & DEST):
                    n = 1
                break
            n += 1
        for attempt in range(2):
            outop = ops[i + n - 1]
            add = bool(outop & ADDF)
            src = -3
            if not (opcode & SRC):
                src = -1
            elif (opcode & SRC) != SRC_FB:
                src = -2
            else:
                for j in range(n):
                    if ops[i + j] & FB_SRC:
                        src = j
            if (n, src, add) in RENDERERS:
                kind = {-1: K_PLAIN, -2: K_EXT}.get(src, {1: K_FB, 2: K_FB2, 3: K_FB3}[n])
                out = outop & DEST
                if n > 1:
                    assert out == 0 and add, 'a feedback chain ends on the output'
                    for j in range(n - 1):
                        assert ops[i + j] & DEST, 'a chain passes through modulators'
                # the loop that renders it (dx_dsp.h): to the output, added to a modulation bus, or written to one
                fn = (kind if kind < K_FB else 2) * 3 + (0 if out == 0 else 1 if add else 2) if n == 1 else 7 + n
                calls.append((i, fn, n, (opcode & SRC) >> 4 if kind == K_EXT else 0, out))
                break
            assert n != 1, 'no renderer'
            n = 1
        i += n
    return calls


def find_checkout():
    cands = sys.argv[1:] + [os.environ.get('MI', ''), 'D:/src/github/music production/eurorack',
                            '/mnt/d/src/github/music production/eurorack']
    for c in cands:
        if c and os.path.exists(os.path.join(c, 'plaits', 'resources.cc')):
            return c
    sys.exit('gen_dx: the eurorack checkout was not found (pass its path)')


def banks(root):
    src = open(os.path.join(root, 'plaits', 'resources.cc'), encoding='latin-1').read()
    out = []
    for b in range(3):
        m = re.search(r'const uint8_t syx_bank_%d\[\] = \{(.*?)\};' % b, src, re.S)
        data = [int(x) for x in re.findall(r'\d+', m.group(1))]
        assert len(data) >= 32 * 128, len(data)
        out.append([unpack(data[i * 128:(i + 1) * 128]) for i in range(32)])
    return out


def u32(x):
    return max(0, min(0xFFFFFFFF, int(round(x))))


def main():
    bk = banks(find_checkout())
    L = []
    w = L.append
    w('/* Generated by gen_dx.py: do not edit. Plaits\' three banks of DX7 patches (plaits/resources.cc syx_bank_0 .. 2)')
    w(' * worked out for Norn\'s six-operator FM (dx_dsp.h), the 32 algorithms as render calls, and the output\'s soft clip.')
    w(' * Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE).')
    w(' * Plaits is Copyright 2016-2021 Emilie Gillet, MIT (see NOTICE). */')
    w('#ifndef DX_TABLES_H')
    w('#define DX_TABLES_H')
    w('#include <stdint.h>')
    w('')
    w('#define DX_BANKS 3')
    w('#define DX_PATCHES 32')
    w('#define DX_TICK %d                       /* samples at 88.2 kHz between envelope steps: the increments below are for it */' % TICK)
    w('')
    w('typedef struct {')
    w('    uint32_t ratio;                       /* the frequency: a ratio to the note (Q24), or, fixed, an increment at 88.2 kHz */')
    w('    uint16_t einc[4];                     /* the envelope\'s four increments a 44.1 kHz sample: (einc / 32768) 2^eexp */')
    w('    int8_t eexp[4];')
    w('    uint8_t elev[4];                      /* its four levels x 16 (a level of 1 doubles the amplitude) */')
    w('    uint8_t fixed, head;                  /* fixed frequency; 127 - its level: the most the scalings may add */')
    w('    uint8_t rs, vs, ams;                  /* rate scaling 0 .. 7, velocity sensitivity 0 .. 7, amp mod sensitivity 0 .. 3 */')
    w('    uint8_t bp, ld, rd, lc, rc;           /* keyboard scaling: break point, depths, curves */')
    w('} dx_op;')
    w('typedef struct {')
    w('    dx_op op[6];                          /* in the DX7\'s order: operator 6 first */')
    w('    int16_t plev[4];                      /* the pitch envelope\'s levels, octaves Q12 */')
    w('    uint16_t pinc[4];                     /* and increments, as einc / eexp */')
    w('    int8_t pexp[4];')
    w('    uint32_t lfo_inc;                     /* the LFO\'s phase a tick, Q32 */')
    w('    uint32_t dly_inc[2];                  /* its delay\'s two increments a tick, Q30 (held at 2^30) */')
    w('    uint16_t amd, pmd;                    /* amp mod depth Q15; pitch mod depth, octaves Q14 */')
    w('    uint8_t alg, fb, reset, lfo_wave, lfo_reset;')
    w('} dx_patch;')
    w('')
    w('static const dx_patch dx_patches[DX_BANKS][DX_PATCHES] = {')
    names = []
    for b in range(3):
        w('  {')
        nb = []
        for p in bk[b]:
            nb.append(p['name'])
            w('    { {   /* %s */' % p['name'].strip())
            for op in p['op']:
                lev, inc, glob = op_envelope(op)
                me = [mant_exp(x) for x in inc]
                r = frequency_ratio(op)
                ratio = u32(r / RATE * 4294967296.0) if op['mode'] else u32(r * 16777216.0)
                w('        { %uu, { %d, %d, %d, %d }, { %d, %d, %d, %d }, { %d, %d, %d, %d }, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d },'
                  % (ratio, me[0][0], me[1][0], me[2][0], me[3][0], me[0][1], me[1][1], me[2][1], me[3][1],
                     lev[0], lev[1], lev[2], lev[3], op['mode'], 127 - glob, op['rs'], op['vs'], op['ams'],
                     op['bp'], op['ld'], op['rd'], op['lc'], op['rc']))
            plev, pinc = pitch_envelope(p)
            pme = [mant_exp(x) for x in pinc]
            d0, d1 = lfo_delay(p['lfo_delay'])
            sec = TICK / RATE
            w('      }, { %d, %d, %d, %d }, { %d, %d, %d, %d }, { %d, %d, %d, %d }, %uu, { %uu, %uu }, %d, %d, %d, %d, %d, %d, %d },'
              % (tuple(int(round(l * 4096.0)) for l in plev) + tuple(m for m, _ in pme) + tuple(e for _, e in pme)
                 + (u32(lfo_frequency(p['lfo_rate']) * sec * 4294967296.0),
                    min(1 << 30, u32(d0 * sec * 1073741824.0)), min(1 << 30, u32(d1 * sec * 1073741824.0)),
                    int(round(p['amd'] * 0.01 * 32768.0)), int(round(p['pmd'] * 0.01 * LUT_PMS[p['pms']] * 16384.0)),
                    p['alg'], p['fb'], p['reset'], p['lfo_wave'], p['lfo_reset'])))
        w('  },')
        names.append(nb)
    w('};')
    w('')
    w('/* the patches\' names, as in the banks */')
    w('static const char dx_patch_name[DX_BANKS][DX_PATCHES][11] = {')
    for nb in names:
        w('  { ' + ', '.join('"%s"' % n.replace('\\', '\\\\').replace('"', '\\"') for n in nb) + ' },')
    w('};')
    w('')
    w('/* the algorithms as render calls (Plaits\' Algorithms<6>::Compile): each starts at operator `op`, renders n of them')
    w(' * in a chain with loop `fn`, reads bus `in` and writes or adds to bus `out` (0: the output; 1, 2: modulation).')
    w(' * n = 0 ends. fn: an operator with no modulation (DX_F_C to the output, _MA added to a bus, _M written to one),')
    w(' * modulated by `in` (DX_F_X..), with its own feedback (DX_F_L..), or a feedback loop over 2 or 3 operators. */')
    w('enum { DX_F_C, DX_F_MA, DX_F_M, DX_F_XC, DX_F_XMA, DX_F_XM, DX_F_LC, DX_F_LMA, DX_F_LM, DX_F_L2, DX_F_L3 };')
    w('typedef struct { uint8_t op, fn, n, in, out; } dx_call;')
    w('static const dx_call dx_alg[32][7] = {')
    modes = []
    for a, ops in enumerate(OPCODES):
        calls = compile_alg(ops)
        w('    { ' + ', '.join('{ %d, %d, %d, %d, %d }' % c for c in calls) + ', { 0, 0, 0, 0, 0 } },   /* %d */' % (a + 1))
        m = [0] * 6
        for (i, fn, n, _, out) in calls:
            for j in range(n):
                last = j == n - 1
                m[i + j] = 1 if last and out == 0 else 0
        modes.append(m)
    w('};')
    w('/* where each operator\'s product goes: 0 up to a phase (Q32: the next operator\'s, or a modulation bus), 1 down to the output bus (Q26) */')
    w('static const uint8_t dx_alg_mode[32][6] = { ' + ', '.join('{ %s }' % ', '.join(map(str, m)) for m in modes) + ' };')
    w('/* bit i: operator i (0 = the DX7\'s operator 6) is a modulator: timbre moves its level */')
    w('static const uint8_t dx_alg_mod[32] = { ' + ', '.join(str(sum(1 << i for i in range(6) if ops[i] & DEST))
                                                              for ops in OPCODES) + ' };')
    w('')
    w('/* stmlib\'s SoftLimit, x (27 + x^2) / (27 + 9 x^2), for x = i / 64 up to 3 (1 from there on), Q15 */')
    tab = []
    for i in range(194):
        x = min(i / 64.0, 3.0)
        tab.append(min(32767, int(round(x * (27.0 + x * x) / (27.0 + 9.0 * x * x) * 32768.0))))
    w('static const int16_t dx_clip_tab[194] = {')
    for i in range(0, 194, 14):
        w('    ' + ', '.join('%5d' % v for v in tab[i:i + 14]) + ',')
    w('};')
    w('')
    w('#endif')
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'dx_tables.h')
    with open(path, 'w', newline='\n') as f:
        f.write('\n'.join(L) + '\n')
    print('wrote', path, 'patches', sum(len(b) for b in bk))


if __name__ == '__main__':
    main()
