#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Does an Opulent Voice receiver take frames whose last bits are missing, as an SX1262 with 255-byte packets would send them?
   gap.py [frames]      Compares: endless signal; 64 of 2168 bits missing with the phase kept, or with a random phase after each gap"""
import numpy as np, subprocess, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools")); import where; MOD = where.ori(""); FIX = where.model()
FD = round(13550 * 2**25 / 32e6) * 32e6 / 2**25; BR = 32 * 32e6 / 18893; FRAME = 2168; OS = 8; FS = 54200 * OS
def bits(n):                                              # tones of ORI's own modulator, one per bit, without its preamble
    x = np.frombuffer(subprocess.run([MOD + "opv-mod", "-S", "N0CALL", "-B", str(n)], capture_output=True).stdout, np.int16).astype(float); x = (x[::2] + 1j * x[1::2]).reshape(-1, 40)
    f = np.angle((x[:, 1:] * x[:, :-1].conj()).sum(1)); return (f[:n * FRAME + 1] > 0).astype(int)
def signal(b, mode, g, pre=24, off=40, jitter=0., offset=1390., sent=2104):
    """b: frames x 2168 tones, the sync word first.  off + pre + sent = 2168"""
    n = len(b); N = n * FRAME * OS + 4000; t = np.arange(N) / FS; f = np.zeros(N); a = np.zeros(N); turn = np.zeros(N)
    for k in range(n):
        t0 = 2000 / FS + k * FRAME / 54200 + (g.uniform(-jitter, jitter) if mode != "endless" else 0)
        s = b[k] if mode == "endless" else np.r_[np.arange(pre) % 2, b[k, :sent]]; t1 = t0 - (0 if mode == "endless" else pre / BR)
        i = np.arange(int(np.ceil(t1 * FS)), min(int(np.ceil((t1 + len(s) / BR) * FS)), N)); q = np.minimum(((t[i] - t1) * BR).astype(int), len(s) - 1); f[i] = (2 * s[q] - 1) * FD; a[i] = 1
        if mode == "random": turn[i] = g.uniform(0, 2 * np.pi)
    return a * np.exp(1j * (np.cumsum(2 * np.pi * (f + offset) / FS) + turn + 1.))
def noisy(x, es, g): s = np.sqrt(OS / 2 / 10 ** (es / 10)); return (x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x)))).astype(np.complex64)
def ori(x):                                               # ORI's receiver with our repairs, 40 samples per symbol
    X = np.fft.fft(x); m = len(x); Y = np.zeros(5 * m, complex); Y[:m // 2] = X[:m // 2]; Y[-(m - m // 2):] = X[m // 2:]; y = np.fft.ifft(Y) * 5 * 3000; o = np.empty(2 * len(y), np.int16); o[::2] = y.real.clip(-32768, 32767); o[1::2] = y.imag.clip(-32768, 32767)
    r = subprocess.run([MOD + "opv-demod", "-s", "-c", "-r", "-q"], input=o.tobytes(), capture_output=True).stdout; return [r[i:i + 134] for i in range(0, len(r) - 133, 134)]
def fpga(x):                                              # the model of our receiver in the B210's chip
    r = subprocess.run([FIX, "amp=1000"], input=x.tobytes(), capture_output=True).stdout.decode().split(); return [bytes.fromhex(h) for h in r if len(h) == 268]
if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 100; g = np.random.default_rng(1); b = bits(n); s0 = [int(c) for c in f"{0x02B8DB:024b}"]
    for k in (0, 1):
        for inv in (0, 1):
            if (b[k:k + 24] ^ inv).tolist() == s0: b = b[k:k + n * FRAME]; print("sync word at", k, "- a one is the", "lower" if inv else "upper", "tone"); break
        else: continue
        break
    b = b[:len(b) // FRAME * FRAME].reshape(-1, FRAME); clean = noisy(signal(b, "endless", g), 30, g); want = set(ori(clean)); w2 = set(fpga(clean)); print(len(b), "frames sent;", len(want), "and", len(w2), "without noise; same:", len(want & w2))
    for name, k in (("endless", {}), ("kept", {}), ("random", {}), ("kept", dict(jitter=1e-6)), ("random", dict(jitter=1e-6))):
        for es in (10, 5, 4, 3, 2): x = noisy(signal(b, name, g, **k), es, g); p = ori(x); q = fpga(x); print(f"{name:8s} {str(k):18s} {es:3d} dB   ORI's receiver {sum(f in want for f in p):4d}   ours {sum(f in want for f in q):4d}   of {len(b)}", flush=True)
