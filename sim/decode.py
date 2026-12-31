#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""A recording of the G2: bursts, frequency error, and what the two receivers make of it.    decode.py FILE CALL [offset_Hz=300000]"""
import sys, numpy as np, gap
from scipy.signal import resample_poly, firwin, fftconvolve
A = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; o = dict(x.split("=") for x in sys.argv[3:]); f0 = float(o.get("offset_Hz", 300000)); fs = 2168000
d = np.fromfile(sys.argv[1], np.int16).astype(np.float32); x = (d[::2] + 1j * d[1::2]); x -= x.mean(); x *= np.exp(-2j * np.pi * f0 * np.arange(len(x)) / fs); y = resample_poly(x, 1, 5).astype(np.complex64)   # 433.6 kS/s = 8 per bit
z = fftconvolve(y, firwin(101, 45e3, fs=gap.FS), "same"); p = np.convolve(np.abs(z) ** 2, np.ones(64) / 64, "same"); floor = np.median(p); on = p > floor * 4
e = np.flatnonzero(np.diff(on.astype(int))); e = e[int(on[0]):]; S = [(a, b) for a, b in zip(e[::2], e[1::2]) if b - a > 200]
print("%d bursts" % len(S)); q = np.angle(z[1:] * z[:-1].conj()) * gap.FS / 2 / np.pi
def show(a, b): v = q[a + 60:b - 60]; h = np.sort(v); print("  %9.4f s  %8.3f ms  %5.1f dB over noise  mean %+6.0f Hz  tones %+7.0f %+7.0f" % (a / gap.FS, (b - a) / gap.FS * 1e3, 10 * np.log10(p[a:b].mean() / floor - 1), v.mean(), np.median(h[:len(h) // 2]), np.median(h[len(h) // 2:])))
for a, b in S[:30]: show(a, b)
if len(S) > 30: print("  ..."); [show(a, b) for a, b in S[-3:]]
np.save(sys.argv[1] + ".y.npy", y)
