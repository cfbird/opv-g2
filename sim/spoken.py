#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Recorded speech as the G2's chip would hear it on the air: Opulent Voice frames from ORI's modulator, noise, the chip's filter, one-bit samples.   spoken.py SPEECH.opv CHANNEL CALLSIGN FILE.signs [Es/N0 in dB]"""
import os, subprocess, sys
import numpy as np
from scipy.signal import butter, sosfilt
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools")); import where, voice
FS = 2168000
def frames(packets, call): return [voice.frame(voice.v.station(call), k, p) for k, p in enumerate(packets)]
def signs(f, es, hz=700., before=1., after=1.5, seed=1):
    g = np.random.default_rng(seed); x = np.frombuffer(subprocess.run([where.ori("opv-mod"), "-R"], input=b"".join(f), capture_output=True).stdout, np.int16).astype(np.float32).view(np.complex64); x = x / np.median(abs(x)) * np.exp(2j * np.pi * hz / FS * np.arange(len(x)))
    x = np.concatenate([np.zeros(int(FS * before)), x, np.zeros(int(FS * after))]); s = np.sqrt(FS / 54200 / 2 / 10 ** (es / 10)); x = x + s * (g.normal(size=len(x)) + 1j * g.normal(size=len(x)))
    y = sosfilt(butter(5, 187200 / 2, fs=FS, output="sos"), x * np.exp(2j * np.pi * 25000 / FS * np.arange(len(x)))); t = (np.arange(int(len(y) / FS * 400000) // 4 * 4 - 4) * FS / 400000).astype(int)
    v = ((y.real[t] > 0) | (y.imag[t] > 0) << 1).astype(np.uint8).reshape(-1, 4); return (v[:, 0] | v[:, 1] << 2 | v[:, 2] << 4 | v[:, 3] << 6).astype(np.uint8).tobytes()
if __name__ == "__main__":
    if len(sys.argv) < 5: sys.exit(__doc__)
    p = [bytes(x) for x in voice.speech.load(sys.argv[1])[int(sys.argv[2]) - 1]]; d = signs(frames(p, sys.argv[3]), float(sys.argv[5]) if len(sys.argv) > 5 else 12); open(sys.argv[4], "wb").write(d); print(f"{sys.argv[4]}: {len(p)} frames from {sys.argv[3]}, {len(d) / 1e5:.1f} s")
