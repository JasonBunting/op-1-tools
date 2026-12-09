#!/usr/bin/env python3
"""Kári's screen art from the art department's reference (research/r3-147/ui/kari-art-handoff.md and
kari-breath-animation.html, 800 x 400 design units). Writes:

  kari.svg    the still art (face, both wind streams, both curls), scaled to the 320 x 160 screen. R246 draws only
              M/L paths, one stroke per element, at most two decimals, so every curve is flattened here.
  kari_art.h  the two curls again, resampled at equal steps along their length (1/64 px), for the live parts the
              screen draws in code: the highlight that runs along each curl with its rotor and the mic marks.

Run from anywhere: python kari/plugin/gen_art.py. Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1
firmware permission (see LICENSE and NOTICE)."""
import math
import os
import re

S = 0.4                                     # design units -> screen units (800 x 400 -> 320 x 160)
W_FACE, W_WIND = 1.1, 1.0                   # stroke widths in screen units (the art's 2.1 and 1.9 come out under 1 px)
FACE, HORN, BASS = '#efeff1', '#719cfa', '#efeff1'

# the reference's paths, verbatim (kari-breath-animation.html)
FACE_D = [
    'M194 107C219 88 250 91 268 112C279 124 287 146 299 173Q303 178 278 181L279 185C295 184 297 198 279 199C295 198 296 214 279 212',
    'M234 131L268 136M238 152C244 160 261 160 266 152',
    'M284 213C295 246 274 250 259 254C243 259 236 267 234 278M272 220C266 238 253 234 239 240C223 246 216 255 214 266'
    'M251 211C246 222 231 221 220 227C208 233 202 239 200 246',
]
HORN_WIND = 'M299 197C355 199 389 172 426 180C451 188 470 192 490 190'
HORN_CURL = 'M490 190C548 186 554 124 520 100C480 72 434 104 448 138C460 172 504 168 506 142C508 130 496 122 486 128'
BASS_WIND = 'M299 203C390 202 440 271 545 270C580 270 620 270 645 266'
BASS_CURL = 'M645 266C674 264 677 233 660 221C640 207 617 223 624 240C630 257 652 255 653 242C654 236 648 232 643 235'


def subpaths(d, step=0.25):
    """absolute M/L/C/Q path -> list of polylines (screen units), curves flattened finely"""
    tok = re.findall(r'[MLCQ]|-?\d*\.?\d+', d)
    out, cur, i, cmd, p = [], None, 0, None, (0.0, 0.0)
    while i < len(tok):
        if tok[i] in 'MLCQ':
            cmd = tok[i]; i += 1
        n = {'M': 2, 'L': 2, 'Q': 4, 'C': 6}[cmd]
        v = [float(t) * S for t in tok[i:i + n]]; i += n
        if cmd == 'M':
            cur = [(v[0], v[1])]; out.append(cur); p = cur[0]; cmd = 'L'; continue
        if cmd == 'L':
            pts = [(v[0], v[1])]
        else:
            c = [p] + [(v[k], v[k + 1]) for k in range(0, n, 2)]
            est = sum(math.dist(c[k], c[k + 1]) for k in range(len(c) - 1))
            m = max(4, int(est / step))
            pts = []
            for j in range(1, m + 1):
                t = j / m
                if cmd == 'Q':
                    a, b, e = c
                    pts.append(tuple((1 - t) ** 2 * a[k] + 2 * (1 - t) * t * b[k] + t * t * e[k] for k in (0, 1)))
                else:
                    a, b, e, f = c
                    pts.append(tuple((1 - t) ** 3 * a[k] + 3 * (1 - t) ** 2 * t * b[k] + 3 * (1 - t) * t * t * e[k]
                                     + t ** 3 * f[k] for k in (0, 1)))
        cur.extend(pts); p = pts[-1]
    return out


def simplify(pl, tol=0.05):
    """drop points within tol px of the line through their neighbours (Douglas-Peucker), and repeats"""
    if len(pl) < 3:
        return pl
    a, b = pl[0], pl[-1]
    L = math.dist(a, b) or 1e-9
    far, idx = 0.0, 0
    for k in range(1, len(pl) - 1):
        q = pl[k]
        dd = abs((b[0] - a[0]) * (a[1] - q[1]) - (a[0] - q[0]) * (b[1] - a[1])) / L
        if dd > far:
            far, idx = dd, k
    if far <= tol:
        return [a, b]
    return simplify(pl[:idx + 1], tol)[:-1] + simplify(pl[idx:], tol)


TURN_COS = -0.985                           # the packer's check (svg_check.py): R246 draws a sharper turn as a spike


def svg_path(pl, colour, w):
    """-> one or more <path> elements; a stroke is split where it turns back (the lips' corners), so each piece
    stays a plain run that R246 draws as drawn"""
    pts, last = [], None
    for x, y in pl:
        s = (round(x, 2), round(y, 2))
        if s != last:
            pts.append(s); last = s
    runs, cur = [], pts[:2]
    for c in pts[2:]:
        a, b = cur[-2], cur[-1]
        v1, v2 = (b[0] - a[0], b[1] - a[1]), (c[0] - b[0], c[1] - b[1])
        if (v1[0] * v2[0] + v1[1] * v2[1]) / (math.hypot(*v1) * math.hypot(*v2)) < TURN_COS:
            runs.append(cur); cur = [b]
        cur.append(c)
    runs.append(cur)
    return [f'<path fill="none" stroke="{colour}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round" '
            f'd="M{"L".join(f"{x:g} {y:g}" for x, y in r)}"/>' for r in runs if len(r) > 1]


def resample(pl, n):
    """n points at equal steps along the polyline"""
    cum = [0.0]
    for k in range(1, len(pl)):
        cum.append(cum[-1] + math.dist(pl[k - 1], pl[k]))
    out, k = [], 0
    for j in range(n):
        s = cum[-1] * j / (n - 1)
        while k < len(pl) - 2 and cum[k + 1] < s:
            k += 1
        t = (s - cum[k]) / ((cum[k + 1] - cum[k]) or 1e-9)
        out.append((pl[k][0] + (pl[k + 1][0] - pl[k][0]) * t, pl[k][1] + (pl[k + 1][1] - pl[k][1]) * t))
    return out, cum[-1]


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    els = []
    for d in FACE_D:
        for pl in subpaths(d):
            els += svg_path(simplify(pl), FACE, W_FACE)
    for d, col in ((HORN_WIND, HORN), (HORN_CURL, HORN), (BASS_WIND, BASS), (BASS_CURL, BASS)):
        for pl in subpaths(d):
            els += svg_path(simplify(pl), col, W_WIND)
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="320" height="160" viewBox="0 0 320 160">\n'
           '<!-- Kari\'s breath (research/r3-147/ui/kari-art-handoff.md), written by gen_art.py: the face, the horn\'s '
           'wind and curl (blue), the bass\'s (white). All still; kari.c draws the highlights, mic marks, the mic and '
           'the text. -->\n' + '\n'.join(els) + '\n</svg>\n')
    open(os.path.join(here, 'kari.svg'), 'w', encoding='utf-8', newline='\n').write(svg)

    h = ['/* Written by gen_art.py: Kári\'s two curls, from the outer entry to the inner tip, at equal steps along their',
         ' * length, in 1/64 screen px. A rotor\'s phase (2^32 a turn) is its highlight\'s place along the curl. */',
         '#ifndef KARI_ART_H', '#define KARI_ART_H', '#include <stdint.h>']
    for name, d, n in (('HORN', HORN_CURL, 129), ('BASS', BASS_CURL, 65)):
        pts, length = resample(subpaths(d, 0.05)[0], n)
        h.append(f'#define KA_{name}_N {n}                       /* length {length:.1f} px */')
        rows = ', '.join(f'{{{round(x * 64)}, {round(y * 64)}}}' for x, y in pts)
        h.append(f'static const int16_t KA_{name}[KA_{name}_N][2] = {{ {rows} }};')
    h.append('#endif')
    open(os.path.join(here, 'kari_art.h'), 'w', encoding='utf-8', newline='\n').write('\n'.join(h) + '\n')
    print(f'kari.svg: {len(els)} strokes, {len(svg)} bytes; kari_art.h written')


if __name__ == '__main__':
    main()
