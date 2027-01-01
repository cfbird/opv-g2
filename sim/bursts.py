#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""The G2's own receiver (build/hear) with transmissions that come and go: short pauses, other frequencies, a neighbour, nonsense in between.   bursts.py [rounds]"""
import sys, numpy as np, hear, receive, check
R = int(sys.argv[1]) if len(sys.argv) > 1 else 12; g = np.random.default_rng(3); FS = receive.FS; bad = 0
def report(what, ok): global bad; bad += not ok; print("ok   " if ok else "WRONG", what, flush=True)
def test(n): return hear.bits(n), [check.test(k) for k in range(n)]
b, good = test(12)
def many(es, pause, offset):
    p = []; F = []
    for r in range(R): p += [np.zeros(int(pause() * FS)), receive.msk(b, g, offset(r))]
    d, z = hear.heard(np.concatenate(p), es, g); f, t = hear.mine(d); return sum(v in good for v in f), f.count(good[0]), sum(v not in good for v in f), len(f)
for es, least, first in ((4, .93, .8), (6, .98, .9), (12, .99, .9)):
    k, a, w, n = many(es, lambda: g.uniform(.05, .5), lambda r: g.uniform(-3000, 3000)); report(f"Es/N0 {es} dB, {R} transmissions of 12 frames, 0.05 to 0.5 s apart, each on another frequency: {k} of {12 * R} right, {a} of {R} first frames, {w} wrong, none twice: {k <= 12 * R}", k >= least * 12 * R and a >= first * R and w <= .03 * 12 * R)
for ms in (0, 5, 10, 20, 30, 45):
    k, a, w, n = many(10, lambda: ms / 1000, lambda r: 1200. * (-1) ** r); report(f"10 dB, {ms} ms apart, on two frequencies in turn: {k} of {12 * R} right, {a} of {R} first frames, {w} wrong", k >= (.8 if ms < 20 else .9) * 12 * R)
d, z = hear.heard(np.zeros(FS * 40), 0, g); f, t = hear.mine(d); report(f"40 s of noise: {len(f)} frames", not f)
b5, g5 = test(50); x = receive.msk(b5, g, 300.); tone = np.exp(-2j * np.pi * 63e3 * np.arange(len(x)) / FS)
for db in (-6, 0, 6): d, z = hear.heard(x + 10 ** (db / 20) * tone, 10, g); f, t = hear.mine(d); report(f"a steady tone 63 kHz below, {db:+d} dB, Es/N0 10 dB: {sum(v in g5 for v in f)} of 50" + ("; the stronger one wins, as with any one-bit receiver" if db > 0 else ""), db > 0 or sum(v in g5 for v in f) >= 49)
d, z = hear.heard(x, 12, g); d = bytearray(d); at = [40000, 90000, 140000]
for i, k in enumerate(at): d[k:k + 800] = bytes([[0x33, 0x00, 0x1B][i]]) * 800      # 8 ms of something else in the middle
f, t = hear.mine(bytes(d)); report(f"three times 8 ms of nonsense in a transmission: {sum(v in g5 for v in f)} of 50 right, {sum(v not in g5 for v in f)} damaged", sum(v in g5 for v in f) >= 41 and g5[-1] in f)
print("all right" if not bad else "WRONG"); sys.exit(bad > 0)
