#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""The G2 listening by itself, on the computer: two stations one after the other from ORI's modulator, noise, the chip's filter and one-bit samples, the firmware's sampling loop and its own receiver, USB.   live.py [Es/N0 in dB]"""
import os, subprocess, sys, tempfile, time
import numpy as np
from scipy.signal import butter, sosfilt
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H + "/../tools"); import where, voice; from record import Ears
FS = 2168000; es = float(sys.argv[1]) if len(sys.argv) > 1 else 9; g = np.random.default_rng(2); bad = 0
def report(what, ok): global bad; bad += not ok; print("ok   " if ok else "WRONG", what, flush=True)
def station(c): v = 0; [v := v * 40 + (" ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/".index(x)) for x in reversed(c)]; return v.to_bytes(6, "big")
def frames(c, n): return [voice.frame(station(c), k, g.integers(0, 256, 80, np.uint8).tobytes()) for k in range(n)]
def signal(f, hz): x = np.frombuffer(subprocess.run([where.ori("opv-mod"), "-R"], input=b"".join(f), capture_output=True).stdout, np.int16).astype(np.float32).view(np.complex64); x = x / np.median(abs(x)); return x * np.exp(2j * np.pi * hz / FS * np.arange(len(x)))
a, b = frames("N0CALL", 40), frames("W1AW/7", 25); x = np.concatenate([np.zeros(FS // 4), signal(a, 822), np.zeros(int(FS * .8)), signal(b, -1500), np.zeros(int(FS * 1.2))])
s = np.sqrt(FS / 54200 / 2 / 10 ** (es / 10)); x = x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x))); y = sosfilt(butter(5, 187200 / 2, fs=FS, output="sos"), x * np.exp(2j * np.pi * 25000 / FS * np.arange(len(x)))); t = (np.arange(int(len(y) / FS * 400000) - 1) * FS / 400000).astype(int)
with tempfile.TemporaryDirectory() as d:
    ((y.real[t] > 0) | (y.imag[t] > 0) << 1).astype(np.uint8).tofile(d + "/air"); p = subprocess.Popen([H + "/../build/board", d + "/air"], stdout=subprocess.PIPE, stderr=open(d + "/err", "w"), text=True); r = Ears(p.stdout.readline().strip()); r.say("listen all"); got = []; e = time.time() + 60; told = []
    while time.time() < e and len(told) < 2:
        l = r.line("", .5)
        if l is None: continue
        if len(l) == 268: got.append(bytes.fromhex(l))
        else: print("  ", l); told += [l] if "with sound" in l else []
    r.say("quiet"); l = r.line("listened", 5); print("  ", l); err = open(d + "/err").read(); p.kill(); p.wait()
report(f"Es/N0 {es:g} dB: {sum(f in got for f in a)} of 40 and {sum(f in got for f in b)} of 25 frames, {sum(f not in a + b for f in got)} wrong, in order: {got == a + b}", got == a + b if es > 6 else sum(f in got for f in a + b) > 60)
report("both stations told apart", [w.split(",")[0] for w in told] == ["N0CALL: 40 frames", "W1AW/7: 25 frames"] and all(int(w.split()[1]) == int(w.split()[3]) for w in told)); report("nothing lost on the way", bool(l) and "0 late, 0 bytes and 0 rounds lost" in l and "FAULT" not in err)
print("all right" if not bad else "WRONG"); sys.exit(bad > 0)
