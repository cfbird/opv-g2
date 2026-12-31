#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Level over time near one frequency in a recording of 16-bit I/Q.    look.py FILE [offset_Hz=300000] [rate=2168000]"""
import sys, numpy as np
o = dict(x.split("=") for x in sys.argv[2:]); fs = float(o.get("rate", 2168000)); f0 = float(o.get("offset_Hz", 300000))
d = np.fromfile(sys.argv[1], np.int16).astype(np.float32); print("largest value %d of 32767" % np.abs(d).max()); x = (d[::2] + 1j * d[1::2]) / 32768; n = 4096; k = len(x) // n
P = np.abs(np.fft.fftshift(np.fft.fft(x[:k * n].reshape(k, n) * np.hanning(n), axis=1), axes=1)) ** 2 / (n * (np.hanning(n) ** 2).sum()) ; f = np.fft.fftshift(np.fft.fftfreq(n, 1 / fs))
m = np.abs(f - f0) < 40e3; q = np.abs(np.abs(f - f0) - 120e3) < 30e3; ch = 10 * np.log10(P[:, m].sum(1)); side = 10 * np.log10(P[:, q].sum(1) * m.sum() / q.sum())
print("%.2f s; channel (80 kHz): median %.1f, 99 %% %.1f, highest %.1f dBFS; beside it: median %.1f, highest %.1f" % (len(x) / fs, np.median(ch), np.percentile(ch, 99), ch.max(), np.median(side), side.max()))
a = P.mean(0); i = np.argsort(a)[::-1][:6]; print("strongest lines:", ", ".join("%+.1f kHz %.0f dBFS" % (f[j] / 1e3, 10 * np.log10(a[j])) for j in i))
