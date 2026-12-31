#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Which test frames the two receivers got out of a recording (after decode.py).    frames.py FILE from_s to_s"""
import sys, numpy as np, gap
y = np.load(sys.argv[1] + ".y.npy"); a, b = (int(float(v) * gap.FS) for v in sys.argv[2:4]); x = y[a:b]; x = x / np.sqrt((np.abs(x) ** 2).mean())
for name, r in (("ORI's receiver", gap.ori(x)), ("ours", gap.fpga(x.astype(np.complex64)))):
    good = [f for f in r if f[12:] and all((f[12 + i] - f[12]) & 255 == i for i in range(122))]; k = [f[12] for f in good]
    print("%-15s %d frames out, %d with a perfect test pattern, numbers %s" % (name, len(r), len(good), k if len(k) < 12 else "%s ... %s, missing %s" % (k[:3], k[-3:], sorted(set(range(min(k), max(k) + 1)) - set(k)))), "| sender", {f[:6].hex() for f in good})
