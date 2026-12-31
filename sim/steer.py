#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Opulent Voice without a gap: during an endless carrier the frequency register of the SX1262 is written once per bit (sx1262-re measured 125,000 writes a second).
What do a slow synthesizer and badly timed writes cost?     steer.py [frames]
The synthesizer is a second-order low-pass fitted to the response sx1262-re measured (+1.2 dB at 50 kHz, -0.3 at 100, -4.8 at 200, -11.8 at 400).  Timing: the writes are scattered around their right moments; a write at the wrong moment leaves a phase error that stays."""
import sys, numpy as np, gap, check
from scipy.signal import bilinear_zpk, lfilter, zpk2tf
from scipy.signal import resample_poly
OS = 80; FS = 54200 * OS
def fit():
    f = np.array([50, 100, 200, 400]); want = np.array([1.2, -.3, -4.8, -11.8]); best = None
    for f0 in np.arange(60, 250, 2.):
        for z in np.arange(.3, 1.2, .02):
            h = 1 / (1 - (f / f0) ** 2 + 2j * z * f / f0); e = ((20 * np.log10(abs(h)) - want) ** 2).sum()
            if best is None or e < best[0]: best = (e, f0, z)
    return best
def steer(b, g, jitter, slow, f0=0, z=0):
    n = len(b); t = np.sort(np.maximum(0, (np.arange(n) + .5) * OS + g.normal(size=n) * jitter * FS + (g.random(n) < slow[0]) * slow[1] * FS))       # samples; an equal delay of all writes does no harm, only their scatter (jitter: standard deviation in seconds).  Now and then one is late by slow[1] seconds
    f = np.zeros(n * OS + OS); lo = np.floor(t).astype(int); step = np.diff(np.r_[0., 2. * b - 1]) * gap.FD
    np.add.at(f, lo, step * (1 - (t - lo))); np.add.at(f, lo + 1, step * (t - lo)); f = np.cumsum(f)
    if f0:
        w = 2 * np.pi * f0 * 1e3; p = w * (-z + 1j * np.sqrt(max(1 - z * z, 1e-9))) if z < 1 else -w; poles = [p, np.conj(p)] if z < 1 else [-w, -w]; B, A = zpk2tf(*bilinear_zpk([], poles, w * w, FS)); f = lfilter(B.real, A.real, f)
    return np.exp(2j * np.pi * np.cumsum(f + 700.) / FS)
if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 100; g = np.random.default_rng(6); air = check.run("endless", n, "extends=1")[2]; b = (np.frombuffer(air[0][2].encode(), np.uint8) - 48).astype(int); want = {check.test(k) for k in range(n)}
    e, f0, z = fit(); print(f"synthesizer: {f0:.0f} kHz, damping {z:.2f} (error {np.sqrt(e / 4):.1f} dB)"); ES = (2, 3, 4, 6, 10)
    print(" " * 58 + "frames right of", n, "at Es/N0 " + " ".join(f"{e:7.0f}" for e in ES), "dB   (ORI's receiver / ours)")
    for name, a in (("ideal", (0, (0, 0))), ("slow synthesizer", (0, (0, 0), f0, z)), ("  writes scattered by 0.1 us", (.1e-6, (0, 0), f0, z)), ("  writes scattered by 0.2 us", (.2e-6, (0, 0), f0, z)), ("  writes scattered by 0.5 us", (.5e-6, (0, 0), f0, z)), ("  writes scattered by 1 us", (1e-6, (0, 0), f0, z)), ("  0.1 us, 1 write in 500 late by 5 us", (.1e-6, (.002, 5e-6), f0, z)), ("  0.1 us, 1 write in 500 late by 15 us", (.1e-6, (.002, 15e-6), f0, z))):
        x = resample_poly(steer(b, g, *a), 1, OS // gap.OS); r = []
        for es in ES: y = gap.noisy(np.r_[np.zeros(400), x, np.zeros(4000)], es, g); r.append(f"{sum(f in want for f in gap.ori(y))}/{sum(f in want for f in gap.fpga(y))}".rjust(7))
        print(f"{name:82s} " + " ".join(r), flush=True)
