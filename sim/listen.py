#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""The G2 as a receiver, the whole way on the computer: Opulent Voice frames, noise, the chip's filter and its one-bit samples, the firmware's sampling loop, USB, tools/record.py, ORI's receiver.    listen.py [frames]"""
import os, subprocess, sys, tempfile
import numpy as np, check, gap, receive as R
H = os.path.dirname(os.path.abspath(__file__)); bad = 0
def report(what, ok): global bad; bad += not ok; print("ok   " if ok else "WRONG", what, flush=True)
n = int(sys.argv[1]) if len(sys.argv) > 1 else 100; g = np.random.default_rng(11); air = check.run("endless", n, "extends=1")[2]; b = (np.frombuffer(air[0][2].encode(), np.uint8) - 48).astype(int)[64:]
sys.path.insert(0, H + "/../tools"); import record
with tempfile.TemporaryDirectory() as d:
    for k, (khz, width, step, es) in enumerate(((187, 187200, 40, 12), (187, 187200, 40, 5), (117, 117300, 64, 12), (234, 234300, 32, 12), (467, 467000, 16, 14))):
        rate = 16000000 // step; tune = rate // 16; x = R.msk(b, g, 900.); x = np.r_[np.zeros(4000), x, np.zeros(4000)]; s = np.sqrt(R.OS / 2 / 10 ** (es / 10)); x = x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x)))
        y = R.channel(x, width, tune); t = np.arange(0, len(y) - 1, R.FS / rate).astype(int); v = ((y.real[t] > 0) | (y.imag[t] > 0) << 1).astype(np.uint8); v.tofile(d + "/air")
        p = subprocess.Popen([H + "/../build/board", d + "/air"], stdout=subprocess.PIPE, stderr=open(d + "/err", "w"), text=True); port = p.stdout.readline().strip(); name = f"{d}/r{k}"
        sec = min(30, n * .04 + .1); r = subprocess.run([sys.executable, H + "/../tools/record.py", name, "port=" + port, f"seconds={sec}", f"filter={khz}"], capture_output=True, text=True); err = open(d + "/err").read(); p.kill(); p.wait()
        if not os.path.exists(name + ".signs"): report(f"{khz} kHz: no recording | {r.stdout[-600:]} {r.stderr[-300:]} {err}", False); continue
        z = np.fromfile(name + ".signs", np.uint8); q = (z[:, None] >> np.array([0, 2, 4, 6]) & 3).ravel().astype(np.uint8); w = v.tobytes() * 3; at = w.find(q[:400].tobytes()); same = at >= 0 and w[at:at + min(len(q), 2 * len(v))] == q[:2 * len(v)].tobytes()
        i = np.fromfile(name + ".i16", np.int16).astype(np.float32).view(np.complex64); i = i * np.exp(-2j * np.pi * 300e3 / record.FS * np.arange(len(i))); o = subprocess.run([gap.MOD + "opv-demod", "-s", "-c", "-r", "-q"], input=i.astype(np.complex64).view(np.float32).clip(-32000, 32000).astype(np.int16).tobytes(), capture_output=True).stdout; got = {o[j:j + 134] for j in range(0, len(o) - 133, 134)}; want = {check.test(j) for j in range(n)}
        if k == 0: print(r.stdout.replace(d, ""))
        report(f"{khz} kHz filter, {rate} samples a second, {es} dB: every sample as the chip gave it: {same}; {len(got & want)} of {n} frames, {len(got - want)} wrong; {' '.join(err.split())}", same and len(got & want) >= .95 * n and not got - want and f"tuned to {925100000 - tune}" in err and "FAULT" not in err and r.returncode == 0)
print("all right" if not bad else "WRONG"); sys.exit(bad > 0)
