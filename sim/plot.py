#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""docs/receive.png from the lines receive.py prints.    plot.py OUT.png FILE...      (ORI's receiver where there are two)"""
import re, sys, matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
L = {"linear": ("normal radio", "#2a78d6", "o"), "signs156": ("the chip's one-bit samples", "#c2540a", "s"), "modem117": ("the chip's own FSK receiver", "#4a3aa7", "^")}
fig, ax = plt.subplots(figsize=(7.6, 3.9), dpi=160); fig.patch.set_facecolor("#fcfcfb"); ax.set_facecolor("#fcfcfb")
for f in sys.argv[2:]:
    t = open(f).read().splitlines(); n = int(re.search(r"right of (\d+)", t[1])[1]); es = [float(v) for v in t[1].split("Es/N0 of")[1].split(" dB")[0].split()]
    for l in t[2:]:
        w = l.split(); k = w[0] + ("" if w[0] == "linear" else w[1])
        if k not in L: continue
        y = [100 * int(v.split("/")[0]) / n for v in l.split("kHz")[-1].split()]; name, c, m = L[k]; ax.plot(es, y, color=c, marker=m, lw=2, ms=7, mec="#fcfcfb", mew=1.5); left = k == "linear"; ax.annotate(name, (es[1], y[1]), xytext=(-10 if left else 10, -4), textcoords="offset points", ha="right" if left else "left", color="#0b0b0b", fontsize=9.5)
ax.set_xlabel("signal: energy per transmitted bit over noise density, dB", color="#52514e"); ax.set_ylabel("frames received, %", color="#52514e"); ax.set_ylim(-3, 104); ax.set_xlim(.5, 10.5); ax.grid(axis="y", color="#e1e0d9", lw=1); ax.tick_params(colors="#52514e", length=0)
for s in ax.spines.values(): s.set_visible(False)
ax.set_title("Opulent Voice received three ways (calculated, 300 frames per point)", loc="left", color="#0b0b0b", fontsize=11); fig.tight_layout(); fig.savefig(sys.argv[1])
