#!/usr/bin/env python3
"""Norn's string machine: the filter's table (sm_dsp.h sm_fit_tab). Prints it; paste it into sm_dsp.h.

Plaits' filter is stmlib's NaiveSvf (lp += f bp; hp = in - bp - lp; bp += f hp) with f = 2 pi x cutoff at its own
47,872 Hz. Near its top (cutoff 7.56 kHz, f 0.99) that filter is nearly flat: a plain 2 pi x cutoff at 88.2 kHz would
be a real low-pass there, 8 dB down at 16 kHz. So for each cutoff the same filter's f at 88.2 kHz is fitted to Plaits'
response (dB, 50 Hz .. 18 kHz, where Plaits is above -40 dB): within 0.6 dB rms. The table is that f over the plain
2 pi x cutoff / 88,200, Q14, at cutoffs of i x 2^23 as an increment (2^32 = 88.2 kHz), i = 0 .. 44.
Needs numpy and scipy.   python gen_sm.py
Copyright (C) 2026 Jason Bunting. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE)."""
import numpy as np
from scipy.optimize import minimize_scalar

FS48, FS = 47872.34, 88200.0
HZ = np.geomspace(50, 18000, 80)

def resp(f, fs):
    out = []
    A = np.array([[1, f], [-f, 1 - f - f * f]]); B = np.array([0, f]); C = np.array([1, f])
    for hz in HZ:
        z = np.exp(2j * np.pi * hz / fs)
        out.append(abs(C @ np.linalg.solve(z * np.eye(2) - A, B)))
    return 20 * np.log10(np.maximum(out, 1e-6))

tab, worst = [], 0
for i in range(45):
    cut = i * 2.0 ** 23 / 2.0 ** 32 * FS                 # Hz
    f48, lin = 2 * np.pi * cut / FS48, 2 * np.pi * cut / FS
    if i == 0:
        tab.append(1.0); continue
    a = resp(f48, FS48); w = a > -40
    err = lambda fp: np.sqrt(np.mean((resp(fp, FS) - a)[w] ** 2))
    r = minimize_scalar(err, bounds=(0.9 * lin, min(2.0 * lin, 1.15)), method='bounded', options={'xatol': 1e-6})
    tab.append(r.x / lin); worst = max(worst, r.fun)
q = [int(round(t * 16384)) for t in tab]
print("/* gen_sm.py: worst fit %.2f dB rms */" % worst)
print("static const int16_t sm_fit_tab[45] = {")
for i in range(0, 45, 12): print("    " + ", ".join("%d" % v for v in q[i:i + 12]) + ",")
print("};")
