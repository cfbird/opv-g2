#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Could an SX1262 receive Opulent Voice?  Compares three ways at the same signal and noise, 100 frames each:    receive.py [frames] [all|linear|signs|modem or signs156] [dB,dB,...]
  linear    a normal radio (what a B210 gives)
  signs     the chip's one-bit I/Q (register 0x0587): channel filter, then only the signs of I and Q
  modem     the chip's own FSK receiver as I understand it: filter, limiter, discriminator, one hard decision per bit, 255 of 268 bytes, the rest unknown (no real chip behind this one)
Es/N0: energy per coded bit over noise density.  The filter is a model (5th-order Butterworth of the given two-sided width), the chip's own shape is not published."""
import sys, numpy as np, gap, check
from fractions import Fraction
from scipy.signal import butter, sosfilt, resample_poly
OS = 80; FS = 54200 * OS                                        # 4.336 MS/s, so that the signs are taken from something close to continuous
def msk(b, g, offset): f = np.repeat(2. * b - 1, OS) * gap.FD + offset; return np.exp(1j * (np.cumsum(2 * np.pi * f / FS) + g.uniform(0, 6.28)))
def channel(x, width, tune):                                    # tune: the chip is tuned this much below the signal
    x = x * np.exp(2j * np.pi * tune * np.arange(len(x)) / FS); return sosfilt(butter(5, width / 2, fs=FS, output="sos"), x)
def signs(y, rate, tune, g):
    k = np.arange(0, len(y) - 1, FS / rate).astype(int); s = np.where(y.real[k] > 0, 1., -1.) + 1j * np.where(y.imag[k] > 0, 1., -1.); s = s * np.exp(-2j * np.pi * tune * np.arange(len(s)) / rate)
    r = Fraction(gap.FS, rate); return resample_poly(s, r.numerator, r.denominator)
# --- hard decisions: discriminator, then a Viterbi decoder of its own
P = np.array([(p := k % 32 * 67 + k // 32) ^ 7 for k in range(2144)])      # as in frame.h; there bit 0 is the last of a byte on the air
OUT = np.array([[[bin((i << 6 | s) & m).count("1") & 1 for m in (0x67, 0x76)] for i in (0, 1)] for s in range(64)])      # state, input -> two code bits
def viterbi(m):                                                 # m: frames x 2144, positive for a one, 0: unknown.  The code is a ring: three times round, the middle counts
    n = len(m); m = np.concatenate([m, m, m], 1); T = m.shape[1] // 2; cost = np.zeros((n, 64)); back = np.empty((T, n, 64), np.uint8); prev = np.array([[(s >> 1) | (h << 5) for h in (0, 1)] for s in range(64)]); bit = np.arange(64) & 1
    c = 2. * OUT[prev, bit[:, None]] - 1                        # 64 x 2 x 2
    for t in range(T): q = cost[:, prev] + m[:, 2 * t, None, None] * c[None, :, :, 0] + m[:, 2 * t + 1, None, None] * c[None, :, :, 1]; back[t] = q.argmax(2); cost = q.max(2); cost -= cost.max(1, keepdims=True)
    s = cost.argmax(1); o = np.empty((n, T), np.uint8)
    for t in range(T - 1, -1, -1): o[:, t] = s & 1; s = prev[s, back[t, np.arange(n), s]]
    return o[:, T // 3:2 * T // 3]
def frames(bits):                                               # decoder output (last byte first) -> 134 bytes, whitening off
    b = np.packbits(bits.reshape(len(bits), 134, 8), axis=2)[:, ::-1, 0]; w = []; s = 0xFF
    for _ in range(134):
        v = 0
        for _ in range(8): v = v << 1 | s >> 7; s = (s << 1 | ((s >> 7 ^ s >> 6 ^ s >> 4 ^ s >> 2) & 1)) & 0xFF
        w.append(v)
    return [bytes(r) for r in b ^ np.array(w, np.uint8)]
def modem(y, n, width, known=255 * 8):
    d = np.angle(y[1:] * y[:-1].conj()); c = np.cumsum(np.r_[0, d]); best = None
    for lag in range(0, OS, 4):                                 # bit timing: where the decisions are clearest (a real chip finds it from the preamble)
        k = lag + OS * np.arange(n * gap.FRAME + 1); k = k[k < len(c)]; v = np.diff(c[k]); q = np.abs(v - np.median(v)).mean()
        if best is None or q > best[0]: best = (q, v - np.mean(v))
    v = best[1]; v = np.r_[v, np.zeros(n * gap.FRAME - len(v))].reshape(n, -1); m = -np.sign(v[:, 24:]); m[:, known:] = 0; return frames(viterbi(m[:, P]))   # a one is the lower tone
if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 100; g = np.random.default_rng(5); air = check.run("endless", n, "extends=1")[2]      # the firmware's own encoder, on the simulated chip
    b = (np.frombuffer(air[0][2].encode(), np.uint8) - 48).astype(int)[64:].reshape(n, -1); want = [check.test(k) for k in range(n)]
    print("check: this decoder gets", sum(p == q for p, q in zip(frames(viterbi((1. - 2 * b[:, 24:])[:, P])), want)), "of", n, "frames without noise")
    good = set(want); got = lambda r: sum(x in good for x in r)              # the test frames repeat after 256
    ES = [float(v) for v in sys.argv[3].split(",")] if len(sys.argv) > 3 else (1, 2, 3, 4, 5, 6, 8, 10); ways = [("linear", 0, 0, 0), ("signs", 117300, 250000, 0), ("signs", 117300, 250000, 15625), ("signs", 156200, 400000, 25000), ("signs", 234300, 500000, 31250), ("signs", 467000, 1000000, 62500), ("modem", 117300, 0, 0), ("modem", 93800, 0, 0)]
    print("frames right of", n, "at Es/N0 of   " + "  ".join(f"{e:7g}" for e in ES), "dB    (signs, linear: ORI's receiver / ours)")
    for way, width, rate, tune in ways:
        if len(sys.argv) > 2 and sys.argv[2] not in ("all", way, f"{way}{width // 1000}"): continue
        r = []
        for es in ES:
            x = msk(b.ravel(), g, 700.); x = np.r_[np.zeros(4000), x, np.zeros(40000)]; s = np.sqrt(OS / 2 / 10 ** (es / 10)); x = x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x)))
            if way == "modem": y = channel(x, width, 0); r.append(f"{got(modem(y[4000:], n, width)):7d}"); continue
            z = resample_poly(x, 1, OS // gap.OS) if way == "linear" else signs(channel(x, width, tune), rate, tune, g); z = (z / np.sqrt((np.abs(z) ** 2).mean())).astype(np.complex64)
            r.append(f"{got(gap.ori(z))}/{got(gap.fpga(z))}".rjust(7))
        print(f"{way:7s}{width / 1e3:6.0f} kHz {rate / 1e3:5.0f} kS/s {-tune / 1e3:+6.1f} kHz " + "  ".join(r), flush=True)
