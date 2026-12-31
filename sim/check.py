#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""The whole way on the computer: the firmware's sender, the simulated SX1262, noise, and two Opulent Voice receivers (ORI's and ours).    check.py [frames]"""
import subprocess, sys, os
import numpy as np, gap
H = os.path.dirname(os.path.abspath(__file__)); RUN = H + "/../build/run"; bad = 0
def report(what, ok, more=""): global bad; bad += not ok; print("ok   " if ok else "WRONG", what, more, flush=True)
def test(k): return bytes.fromhex(CALL + "bbaadd000000") + bytes((k + i) & 255 for i in range(122))
CALL = f"{sum(v * 40 ** i for i, v in enumerate([14, 27, 3, 1, 12, 12])):012x}"        # N0CALL
def run(*a): r = subprocess.run([RUN, *map(str, a)], capture_output=True, text=True); return r.returncode, r.stderr.strip(), [l.split() for l in r.stdout.splitlines()]
def signal(air, g, mode="kept", offset=1390., ppm=1.5, jitter=0.):
    a0 = int(air[0][0]); N = int((int(air[-1][1]) - a0) * 1e-9 * gap.FS) + 6000; f = np.zeros(N); on = np.zeros(N); turn = np.zeros(N)
    for s, e, b in air:
        t0 = (int(s) - a0) * 1e-9 + 2000 / gap.FS + g.uniform(-jitter, jitter); r = gap.BR * (1 + ppm * 1e-6); n = len(b) if b != "carrier" else 0
        i = np.arange(int(np.ceil(t0 * gap.FS)), int(np.ceil((t0 + (n / r if n else (int(e) - int(s)) * 1e-9)) * gap.FS))); on[i] = 1
        if n: v = np.frombuffer(b.encode(), np.uint8) - 48.; f[i] = (2 * v[np.minimum(((i / gap.FS - t0) * r).astype(int), n - 1)] - 1) * gap.FD
        if mode == "random": turn[i] = g.uniform(0, 2 * np.pi)
    return on * np.exp(1j * (np.cumsum(2 * np.pi * (f + offset) / gap.FS) + turn))
if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 100; g = np.random.default_rng(2); sent = [test(k) for k in range(n)]
    ref = np.frombuffer(subprocess.run([gap.MOD + "opv-mod", "-S", "N0CALL", "-B", "3"], capture_output=True).stdout, np.int16).astype(float); ref = (ref[::2] + 1j * ref[1::2]).reshape(-1, 40); ref = (np.angle((ref[:, 1:] * ref[:, :-1].conj()).sum(1)) > 0).astype(int)[:3 * 2168]
    c, e, air = run("endless", 3, "extends=1"); b = np.array([int(x) for x in air[0][2]])[64:]; report("every bit as from ORI's modulator", c == 0 and len(b) == 3 * 2168 and (b[1:] == ref[1:]).all(), e)
    c, e, air = run("packets", n); s = [int(a[0]) for a in air]; d = np.diff(s); report(f"packets: a frame every {d.mean() / 1e3:.2f} us", c == 0 and len(air) == n and np.abs(d - 40000023).max() < 1000, e)
    report("  each has the 2,104 first bits of its frame", all(a[2][24:] == "".join(map(str, ref[k * 2168:k * 2168 + 2104])) for k, a in list(enumerate(air[:3]))[1:]))
    for mode in ("kept", "random"):
        for es in (12, 6, 4):
            x = gap.noisy(signal(air, g, mode, jitter=.3e-6), es, g); p, q = gap.ori(x), gap.fpga(x); a, b = len(set(p) & set(sent)), len(set(q) & set(sent)); report(f"packets, phase {mode}, {es} dB: ORI's receiver {a}, ours {b} of {n}; {len(set(p) - set(sent))} and {len(set(q) - set(sent))} wrong", mode == "random" or min(a, b) >= n - 2)
    c, e, air = run("endless", n, "extends=1"); x = gap.noisy(signal(air, g), 4, g); a, b = len(set(gap.ori(x)) & set(sent)), len(set(gap.fpga(x)) & set(sent)); report(f"endless, 4 dB: ORI's receiver {a}, ours {b} of {n}", c == 0 and min(a, b) >= n - 2, e)
    for a, w in (("endless 100", "only255 1"), ("endless 1", "only255 1"), ("endless 1 block=1", "only255 1"), ("endless 1 extends=1 block=1", "cut 0"), ("endless 6250 extends=1 ppm=40", "cut 0"), ("endless 6250 extends=1 ppm=-40", "cut 0"), ("packets 6250 ppm=40", "cut 0"), ("endless 1 extends=1", "cut 0"), ("endless 2 extends=1", "cut 0"), ("packets 1", "cut 0"), ("packets 100 stop=1", "stopped 1"), ("endless 100 extends=1 stop=1", "stopped 1"), ("packets 100 hang=0.1", "chip 0"), ("endless 100 extends=1 hang=0.5", "chip 0"), ("packets 20 slow=60000", "late 19"), ("endless 100 extends=1 block=1", "cut 1, stopped 0, chip 1, only255 0"), ("endless 20 extends=1 slow=35100", "only255 0"), ("endless 20 slow=35100", "only255 1"), ("endless 100 extends=1 block=50", "cut 1"), ("endless 3 block=1", "cut 1"), ("endless 100 runaway=1", "cut 1"), ("endless 256 extends=1", "cut 0"), ("packets 100 block=50", "late 1"), ("packets 0", "0 frames"), ("endless 0", "0 frames")):
        c, e, air = run(*a.split()); report(a + ": " + w, c == 0 and w in e, e.replace("\n", " | "))
    x = gap.noisy(signal(run("packets", n)[2], g, ppm=20), 4, g); a, b = len(set(gap.ori(x)) & set(sent)), len(set(gap.fpga(x)) & set(sent)); report(f"packets, the two clocks of the G2 20 ppm apart, 4 dB: ORI's receiver {a}, ours {b} of {n}", min(a, b) >= n - 2)
    c, e, air = run("morse", 1); k = [(int(b) - int(a)) / 66.667e6 for a, b, _ in air]; report("Morse: " + "".join("-" if v > 2 else "." for v in k), c == 0 and "".join("-" if v > 2 else "." for v in k) == "-.-----" + "-.-.." + "-.-...-.." and max(abs(v - round(v)) for v in k) < .02)
    print("all right" if not bad else f"{bad} WRONG"); sys.exit(bad > 0)
