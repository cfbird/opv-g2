#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Lets a USRP B210 send Opulent Voice for a G2 to receive, and the callsign in Morse after it.   send.py CALLSIGN FILE.i16 [seconds=8 | frames=FILE] [freq=925.1] [gain=30] [SEND]
Without SEND it only makes the file (2.168 MS/s, the station at +300 kHz) and transmits nothing.  frames: 134 bytes each, for example from hear.py save=; otherwise ORI's test frames.  A licence is needed, and gain is limited to 45."""
import os, subprocess, sys
import numpy as np
from scipy.signal import fftconvolve
import where
FS = 2168000; HIGHEST = 45
CODE = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-", ".- -... -.-. -.. . ..-. --. .... .. .--- -.- .-.. -- -. --- .--. --.- .-. ... - ..- ...- .-- -..- -.-- --.. ----- .---- ..--- ...-- ....- ..... -.... --... ---.. ----. -..-. -....-".split()))
def morse(call, wpm=18):
    dit = int(FS * 1.2 / wpm); x = []
    for c in call:
        for s in CODE[c]: x += [np.ones(dit * (3 if s == "-" else 1)), np.zeros(dit)]
        x += [np.zeros(2 * dit)]
    r = np.sin(np.linspace(0, np.pi / 2, FS // 200)) ** 2; return fftconvolve(np.concatenate(x), np.diff(r, prepend=0), "same")          # soft edges, 5 ms
if __name__ == "__main__":
    o = dict(x.split("=", 1) for x in sys.argv[1:] if "=" in x); a = [x for x in sys.argv[1:] if "=" not in x and x != "SEND"]
    if len(a) != 2 or not all(c in CODE for c in a[0].upper()) or len(a[0]) < 3: sys.exit(__doc__)
    call = a[0].upper(); freq = float(o.get("freq", 925.1)); gain = float(o.get("gain", 30))
    if not 902.2 <= freq <= 927.8 or not 0 <= gain <= HIGHEST: sys.exit(f"902.2 to 927.8 MHz, gain 0 to {HIGHEST}")
    mod = where.ori("opv-mod"); d = open(o["frames"], "rb").read() if "frames" in o else b""
    if d and (len(d) % 134 or len(d) > 134 * 3000): sys.exit("frames of 134 bytes, at most two minutes")
    n = len(d) // 134 if d else max(1, min(3000, round(float(o.get("seconds", 8)) * 25)))
    x = subprocess.run([mod, "-R", "-P"], input=d, capture_output=True).stdout if d else subprocess.run([mod, "-S", call, "-P", "-B", str(n)], capture_output=True).stdout
    x = np.frombuffer(x, np.int16).astype(np.float32).view(np.complex64); x = x / abs(x).max(); x = np.concatenate([np.zeros(FS // 5), x, np.zeros(FS // 2), morse(call), np.zeros(FS // 5)]).astype(np.complex64)
    x *= np.exp(2j * np.pi * 300e3 / FS * np.arange(len(x))) * 16000; y = np.empty(2 * len(x), np.int16); y[::2] = x.real; y[1::2] = x.imag; y.tofile(a[1])
    print(f"{a[1]}: {n} frames, then {call} in Morse, {len(x) / FS:.1f} s")
    if "SEND" in sys.argv:
        p = next((p + "/examples/tx_samples_from_file" for p in ("/usr/libexec/uhd", "/usr/lib/uhd") if os.path.exists(p + "/examples/tx_samples_from_file")), "tx_samples_from_file"); print(f"sending at {freq} MHz, gain {gain:g}", flush=True)
        r = subprocess.run([p, "--args", "type=b200,master_clock_rate=34.688e6", "--rate", str(FS), "--freq", str(freq * 1e6 - 3e5), "--gain", str(gain), "--ant", "TX/RX", "--bw", "2.5e6", "--type", "short", "--file", a[1]], capture_output=True, text=True); print("sent" if r.returncode == 0 else "FAILED: " + (r.stdout + r.stderr)[-500:])
    else: print("nothing was transmitted")
