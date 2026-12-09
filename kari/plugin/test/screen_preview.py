#!/usr/bin/env python3
"""Draws test/screen_preview.c's frames over kari.svg: PNG stills and a GIF of slow -> fast -> brake, at native size
(320 x 160) and 3x. A preview of the main graphic only, for review before the OP-1: R246's own line drawing and font
differ in detail, and the left column and page-2 rows are left out (they are unchanged).
  python kari/plugin/test/screen_preview.py build/kari/screen/frames.txt build/kari/screen
Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE)."""
import os
import re
import sys
from PIL import Image, ImageDraw, ImageFont

SS = 8                                       # supersampling for antialiased lines
here = os.path.dirname(os.path.abspath(__file__))
svg = open(os.path.join(here, '..', 'kari.svg'), encoding='utf-8').read()
STILL = []
for m in re.finditer(r'<path [^>]*stroke="(#[0-9a-f]{6})" stroke-width="([\d.]+)"[^>]*d="([^"]+)"', svg):
    nums = [float(v) for v in re.findall(r'-?[\d.]+', m.group(3))]
    STILL.append((m.group(1), float(m.group(2)), list(zip(nums[0::2], nums[1::2]))))


def font(px):
    for f in ('arialn.ttf', 'ARIALN.TTF', 'arial.ttf'):
        try:
            return ImageFont.truetype(f, px * SS)
        except OSError:
            pass
    return ImageFont.load_default()


def frame(rec):
    im = Image.new('RGB', (320 * SS, 160 * SS), 'black')
    d = ImageDraw.Draw(im)
    for col, w, pts in STILL:                     # SVG strokes: screen units
        wpx = max(1, round(w * SS))
        d.line([(x * SS, y * SS) for x, y in pts], fill=col, width=wpx, joint='curve')
        for x, y in (pts[0], pts[-1]):
            d.ellipse([x * SS - wpx / 2, y * SS - wpx / 2, x * SS + wpx / 2, y * SS + wpx / 2], fill=col)
    for x0, y0, x1, y1, w, r, g, b in rec['lines']:   # live lines: width in display px (400 wide) -> / 1.25
        wpx = max(1, round(w / 1024 / 1.25 * SS))
        p0, p1 = (x0 / 1024 * SS, y0 / 1024 * SS), (x1 / 1024 * SS, y1 / 1024 * SS)
        d.line([p0, p1], fill=(r, g, b), width=wpx)
        for x, y in (p0, p1):
            d.ellipse([x - wpx / 2, y - wpx / 2, x + wpx / 2, y + wpx / 2], fill=(r, g, b))
    f8, f12 = font(14), font(18)                  # the OP-1's caps: a label about 10 px tall, a value 13
    for cx, ly, vy, hz, lab in ((253, 30, 41, rec['h'], 'HORN'), (259.2, 112, 123, rec['b'], 'BASS')):
        d.text((cx * SS, ly * SS), lab, fill='#aaaaaa', font=f8, anchor='mt')
        d.text((cx * SS, vy * SS), f'{hz // 100}.{hz % 100:02d} HZ', fill='#efeff1', font=f12, anchor='mt')
    d.text((17 * SS, 15 * SS), rec['motion'], fill='#4d9eff', font=f12)
    d.text((17 * SS, 48 * SS), f"mics {round(rec['mics'] * 100 / 32767)}%", fill='#00ed95', font=f12)
    return im.resize((320, 160), Image.LANCZOS)


def main():
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    frames, cur = [], None
    for line in open(src):
        t = line.split()
        if t[0] == 'F':
            cur = {'name': t[1], 'h': int(t[2]), 'b': int(t[3]), 'mics': int(t[4]), 'motion': t[5], 'lines': []}
            frames.append(cur)
        else:
            cur['lines'].append([int(v) for v in t[1:]])
    anim = [frame(f) for f in frames if f['name'] in ('slow', 'fast', 'brake')]
    big = [a.resize((960, 480), Image.NEAREST) for a in anim]
    big[0].save(os.path.join(out, 'slow_fast_brake.gif'), save_all=True, append_images=big[1:], duration=33, loop=0)
    for name in ('mic_near', 'mic_middle', 'mic_far', 'master_fast'):
        f = [x for x in frames if x['name'] == name][-1]
        im = frame(f)
        im.save(os.path.join(out, f'{name}.png'))
        im.resize((960, 480), Image.NEAREST).save(os.path.join(out, f'{name}_3x.png'))
    still = frame([x for x in frames if x['name'] == 'fast'][-1])
    still.save(os.path.join(out, 'fast.png'))
    still.resize((960, 480), Image.NEAREST).save(os.path.join(out, 'fast_3x.png'))
    print(f'{len(anim)} animation frames, stills in {out}')


if __name__ == '__main__':
    main()
