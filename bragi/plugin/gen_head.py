"""Traces Bragi's woodcut head into bragi.svg and bragi_head.h.

The art (bragi-art-front.png, bragi-art-turn.png): ivory line art on black, cut from the 2026-12-08 head mockup
(ui mockups/bragi-traditional). The turned pose had its painted "o" mouth filled ivory, since bragi.c draws the mouth.

Three poses: "hf" straight on, "hl" turned left (the turned art), "hr" turned right (it, mirrored here). Each is a <g> of filled one-contour paths, in R246's subset (path M/L/Z with
fills): every ivory region's outline is filled ivory and every black hole in it is filled black over it, nested in
order, so no fill rule is needed. Specks smaller than MIN_AREA are dropped; each outline is simplified within EPS
screen units (more where needed to stay at most 256 vertices a path, docs/screen-art.md). Both poses are placed with
the mouth at (MOUTH_X, MOUTH_Y); bragi.c draws the mouth there and turns the group around the neck (PIVOT_*).

Run: python gen_head.py   (writes bragi.svg and bragi_head.h; prints counts and bounds)
"""
import os
import cv2
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SCALE = 0.255                     # screen units per art pixel
MOUTH_X, MOUTH_Y = 160.0, 40.2    # where both poses' mouths land
POSES = [("hf", "bragi-art-front.png", (156, 160)), ("hl", "bragi-art-turn.png", (141, 147))]  # mouth in art px
IVORY, BLACK = "#F0E9D6", "#010101"
MIN_AREA = 0.5                    # screen units^2
EPS = 0.22                        # screen units
MAX_VERTS = 256
INK = (2, 3, 318, 76)             # ink inside this, so a lean (up to 8 degrees) stays above the vowel strip's marks (y 79)


def trace(name, png, mouth):
    img = cv2.imread(os.path.join(HERE, png), cv2.IMREAD_GRAYSCALE)
    img = cv2.GaussianBlur(img, (3, 3), 0)
    _, mask = cv2.threshold(img, 128, 255, cv2.THRESH_BINARY)
    contours, hier = cv2.findContours(mask, cv2.RETR_TREE, cv2.CHAIN_APPROX_NONE)
    hier = hier[0] if hier is not None else []
    mx, my = mouth
    ox, oy = MOUTH_X - mx * SCALE, MOUTH_Y - my * SCALE

    def depth(i):
        d = 0
        while hier[i][3] >= 0:
            i = hier[i][3]
            d += 1
        return d

    kept = {}
    def emit(i, out):
        c = contours[i]
        if cv2.contourArea(c) * SCALE * SCALE < MIN_AREA:
            return                                     # a speck: drop it and everything inside it
        eps = EPS / SCALE
        p = cv2.approxPolyDP(c, eps, True)
        while len(p) > MAX_VERTS:
            eps *= 1.25
            p = cv2.approxPolyDP(c, eps, True)
        if len(p) < 3:
            return
        pts = [(ox + x * SCALE, oy + y * SCALE) for [[x, y]] in p]
        out.append((IVORY if depth(i) % 2 == 0 else BLACK, pts))
        kept[i] = 1
        ch = hier[i][2]
        while ch >= 0:
            emit(ch, out)
            ch = hier[ch][0]

    out = []
    for i in range(len(contours)):
        if hier[i][3] < 0:
            emit(i, out)
    return out


def clean(pts):
    """Rounds to the SVG's two decimals and drops points R246 would draw as spikes: repeats, and points where the
    outline turns back by more than about 170 degrees (the packer refuses both)."""
    pts = [(round(x, 2), round(y, 2)) for x, y in pts]
    changed = True
    while changed and len(pts) > 3:
        changed = False
        for i in range(len(pts)):
            a, b, c = pts[i - 1], pts[i], pts[(i + 1) % len(pts)]
            ux, uy, vx, vy = b[0] - a[0], b[1] - a[1], c[0] - b[0], c[1] - b[1]
            l1, l2 = (ux * ux + uy * uy) ** 0.5, (vx * vx + vy * vy) ** 0.5
            if l1 == 0 or l2 == 0 or (ux * vx + uy * vy) / (l1 * l2) < -0.985:   # = harness/svg_check.py
                del pts[i]
                changed = True
                break
    return pts


def path(fill, pts):
    pts = clean(pts)
    d = "M" + "L".join(f"{x:.2f},{y:.2f}" for x, y in pts) + "Z"
    return f'<path fill="{fill}" d="{d}"/>'


def main():
    groups, report, lo, hi = [], [], [1e9, 1e9], [-1e9, -1e9]
    poses = [(gid, trace(gid, png, mouth)) for gid, png, mouth in POSES]
    poses.append(("hr", [(f, [(2 * MOUTH_X - x, y) for x, y in reversed(p)]) for f, p in poses[1][1]]))
    for gid, shapes in poses:
        groups.append(f'<g id="{gid}">' + "".join(path(f, p) for f, p in shapes) + "</g>")
        verts = sum(len(p) for _, p in shapes)
        report.append(f"{gid}: {len(shapes)} paths, {verts} vertices, most {max(len(p) for _, p in shapes)}")
        for _, p in shapes:
            for x, y in p:
                lo = [min(lo[0], x), min(lo[1], y)]
                hi = [max(hi[0], x), max(hi[1], y)]
    svg = ('<svg xmlns="http://www.w3.org/2000/svg" width="320" height="160" viewBox="0 0 320 160">\n'
           '<!-- bragi: the woodcut head, three poses (hf straight on, hl left, hr right), traced by gen_head.py;'
           ' bragi.c shows one, leans it, and draws the mouth, the vowel strip and the bottom row -->\n'
           + "\n".join(groups) + "\n</svg>\n")
    open(os.path.join(HERE, "bragi.svg"), "w", newline="\n").write(svg)
    # the pivot for leaning: the middle of the neck, under the chin
    h = ("/* bragi_head.h: written by gen_head.py; where bragi.svg's head sits (Q10 screen units) */\n"
         f"#define HEAD_MOUTH_X {round(MOUTH_X * 1024)}   /* where every pose's mouth is */\n"
         f"#define HEAD_MOUTH_Y {round(MOUTH_Y * 1024)}\n"
         f"#define HEAD_SCALE_Q10 {round(SCALE * 1024)}   /* screen units per art pixel */\n"
         f"#define HEAD_PIVOT_X {round(MOUTH_X * 1024)}   /* the neck: a lean turns the head around it */\n"
         f"#define HEAD_PIVOT_Y {round((MOUTH_Y + 26) * 1024)}\n")
    open(os.path.join(HERE, "bragi_head.h"), "w", newline="\n").write(h)
    for r in report:
        print(r)
    print(f"bounds x {lo[0]:.1f}..{hi[0]:.1f}, y {lo[1]:.1f}..{hi[1]:.1f}; svg {len(svg)} bytes")
    bad = lo[0] < INK[0] or lo[1] < INK[1] or hi[0] > INK[2] or hi[1] > INK[3]
    if bad:
        raise SystemExit(f"ink outside x {INK[0]}..{INK[2]}, y {INK[1]}..{INK[3]}")


if __name__ == "__main__":
    main()
