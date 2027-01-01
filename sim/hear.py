#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""How well does the G2's own receiver (hearer.h) hear?  The same one-bit samples (187 kHz filter, 400 kS/s) go to it, to ORI's receiver and to the one in opv-fpga.   hear.py [frames] [dB,dB,...] [hz=OFFSET] [ppm=CLOCK] [only=1]"""
import subprocess, sys, numpy as np, check, gap, receive
from scipy.signal import resample_poly
from fractions import Fraction
RATE = 400000; TUNE = 25000
def bits(n): air = check.run("endless", n, "extends=1")[2]; return (np.frombuffer(air[0][2].encode(), np.uint8) - 48).astype(int)
def heard(x, es, g, ppm=0., lead=4000, tail=40000):
    """MSK at receive.FS -> filter, noise -> the bytes signs.h would deliver, and the complex signs with the station in the middle"""
    x = np.r_[np.zeros(lead), x, np.zeros(tail)]; s = np.sqrt(receive.OS / 2 / 10 ** (es / 10)); x = x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x))); y = receive.channel(x, 187200, TUNE)
    k = np.arange(0, len(y) - 1, receive.FS / RATE * (1 + ppm * 1e-6)).astype(int); i, q = y.real[k] > 0, y.imag[k] > 0; k = len(i) // 4 * 4; v = (i[:k].astype(np.uint8) | q[:k].astype(np.uint8) << 1).reshape(-1, 4)
    b = (v[:, 0] | v[:, 1] << 2 | v[:, 2] << 4 | v[:, 3] << 6).astype(np.uint8).tobytes(); z = (i * 2. - 1) + 1j * (q * 2. - 1); z = z * np.exp(-2j * np.pi * TUNE * np.arange(len(z)) / RATE); return b, z
def mine(b): r = subprocess.run(["build/hear", "/dev/stdin"], input=b + bytes(4000), capture_output=True); return [bytes.fromhex(l) for l in r.stdout.decode().split()], r.stderr.decode().strip()
def others(z): r = Fraction(gap.FS, RATE); z = resample_poly(z, r.numerator, r.denominator); z = (z / np.sqrt((np.abs(z) ** 2).mean())).astype(np.complex64); return gap.ori(z), gap.fpga(z)
if __name__ == "__main__":
    o = dict(a.split("=") for a in sys.argv[1:] if "=" in a); a = [x for x in sys.argv[1:] if "=" not in x]; n = int(a[0]) if a else 100; ES = [float(v) for v in a[1].split(",")] if len(a) > 1 else (2, 2.5, 3, 3.5, 4, 5, 8)
    g = np.random.default_rng(int(o.get("seed", 5))); x = receive.msk(bits(n), g, float(o.get("hz", 700))); good = set(check.test(k) for k in range(n)); right = lambda f: sum(v in good for v in f)
    for es in ES:
        b, z = heard(x, es, g, float(o.get("ppm", 0))); f, t = mine(b); r = "" if "only" in o else "   ORI %d, opv-fpga %d" % tuple(right(v) for v in others(z)); print(f"Es/N0 {es:4.1f} dB: G2 {right(f)} of {n} right, {len(f) - right(f)} wrong{r}   | {t}", flush=True)
