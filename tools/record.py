#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Records what the Station G2 itself hears, as one-bit I/Q, and decodes it.   record.py NAME [freq=925.1] [seconds=5] [filter=187] [port=/dev/ttyACM0]      Receives only.
   record.py NAME file=1       works on NAME.signs again, without the G2      file=again: fetches the last recording once more
Writes NAME.signs (as from the G2, 4 samples to a byte), NAME.txt (its rate and tuning), and NAME.i16: 2.168 MS/s with the station at +300 kHz, as hear.py file= wants it.  filter: 117, 187, 234, 373 or 467 kHz"""
import os, re, select, subprocess, sys, time, zlib
from fractions import Fraction
import numpy as np
from g2 import G2
H = os.path.dirname(os.path.abspath(__file__)); FS = 2168000
class Ears(G2):
    def line(self, begins, t):
        """The next line that begins so.  Whatever else comes is shown"""
        e = time.time() + t
        while time.time() < e:
            while b"\n" in self.text:
                l, self.text = self.text.split(b"\n", 1); l = l.strip(b"\r\0").decode(errors="replace")
                if l.startswith(begins): return l
                if l: print("  ", l)
            self.take(.05)
        return None
    def take(self, t):
        if not select.select([self.f], [], [], t)[0]: return False
        try: d = os.read(self.f, 65536)
        except OSError: d = b""
        if not d: sys.exit("the G2 is gone")
        self.text += d; return True
    def say(self, c): os.write(self.f, c.encode() + b"\n")
    def fetch(self, n):
        """In pieces with a checksum.  Now and then the last 64 bytes of an answer stay in the G2's USB buffer until it has something else to say; "piece 0 0" makes it say something"""
        out = b""; again = nudges = 0; shown = time.time()
        while len(out) < n:
            k = min(4096, n - len(out)); head = b"piece %d %d " % (len(out), k); self.say(head.decode().strip()); e = time.time() + 2; heard = time.time(); d = None
            while time.time() < e:
                p = self.text.find(head); q = self.text.find(b"\n", p) if p >= 0 else -1
                if q >= 0 and len(self.text) > q + k: d = self.text[q + 1:q + 1 + k]; crc = self.text[p:q].split()[3]; self.text = self.text[q + 1 + k:]; break
                if self.take(.02): heard = time.time()
                elif time.time() - heard > .06: self.say("piece 0 0"); nudges += 1; heard = time.time()
            if d is not None and zlib.crc32(d) == int(crc, 16): out += d
            else:
                again += 1                                                    # something came in between: once more
                while self.take(.1) and time.time() < e + 1: pass
                self.text = b""
                if again > 200: sys.exit("the pieces do not come through")
        print(f"   fetched {n} bytes in {time.time() - shown:.1f} s" + (f", {again} pieces twice" if again else "") + (f", {nudges} nudges" if nudges else "")); return out
def unpack(b): b = np.frombuffer(b, np.uint8); s = (b[:, None] >> np.array([0, 2, 4, 6]) & 3).ravel(); return ((s & 1) * 2. - 1 + 1j * ((s >> 1) * 2. - 1)).astype(np.complex64)
def convert(z, rate, below):
    """Mixes the station to the middle, changes the rate to FS, and puts it at +300 kHz"""
    from scipy.signal import resample_poly
    r = Fraction(FS, rate); n = np.arange(len(z)); y = resample_poly(z * np.exp(-2j * np.pi * below / rate * n), r.numerator, r.denominator); y *= np.exp(2j * np.pi * 300e3 / FS * np.arange(len(y))); o = np.empty(2 * len(y), np.int16); y *= 3000 / np.sqrt((abs(y) ** 2).mean()); o[::2] = y.real.clip(-32000, 32000); o[1::2] = y.imag.clip(-32000, 32000); return o
def look(z, rate, below):
    """What is in it: the share of the power around the station, and the same on the other side, where nothing should be"""
    N = 1024; w = np.hanning(N); k = len(z) // N; p = (abs(np.fft.fft(z[:k * N].reshape(k, N) * w, axis=1)) ** 2).mean(0); p /= p.sum(); f = np.fft.fftfreq(N, 1 / rate); b = lambda c: p[abs(f - c) < 27e3].sum(); q = p * (abs(f) > 1500); a = np.argmax(q)
    print(f"   within 27 kHz of the station {100 * b(below):.0f} % of the power, on the mirrored side {100 * b(-below):.0f} %; strongest line at {(f[a] - below) / 1e3:+.1f} kHz from it; mean of I {z.real.mean():+.3f}, of Q {z.imag.mean():+.3f}")
if __name__ == "__main__":
    o = dict(x.split("=", 1) for x in sys.argv[1:] if "=" in x); name = next((x for x in sys.argv[1:] if "=" not in x), None) or sys.exit(__doc__)
    if o.get("file") == "again":                                             # what the G2 still has from the last time
        g = Ears(o.get("port", "/dev/ttyACM0")); g.say("recorded"); l = g.line(("recorded: ", "nothing"), 3); print("  ", l or "no answer"); m = re.match(r"recorded: bytes (\d+) ", l or "") or sys.exit(1); d = g.fetch(int(m[1])); open(name + ".signs", "wb").write(d); open(name + ".txt", "w").write(l + "\n")
    elif o.get("file") != "1":
        if os.path.exists(name + ".signs"): sys.exit(name + ".signs exists already")
        g = Ears(o.get("port", "/dev/ttyACM0")); sec = float(o.get("seconds", 5)); g.say(f"freq {float(o.get('freq', 925.1))}"); l = g.line((f"{float(o.get('freq', 925.1)):.4f} MHz", "no: "), 20); print("  ", l)
        if not l or l.startswith("no"): sys.exit(1)
        g.say(f"record {sec} {o.get('filter', 187)}"); l = g.line(("listening", "no: "), 5); print("  ", l)
        if not l or l.startswith("no"): sys.exit(1)
        l = g.line(("recorded: ", "no: "), sec + 3)
        for _ in range(5):
            if l: break
            g.say("recorded"); l = g.line(("recorded: ", "nothing"), 2)      # the USB part of the G2 has slept meanwhile, the line may be lost
        print("  ", l); m = re.match(r"recorded: bytes (\d+) ", l or "")
        if not m or not int(m[1]): sys.exit(1)
        d = g.fetch(int(m[1])); open(name + ".signs", "wb").write(d); open(name + ".txt", "w").write(l + "\n")
    l = open(name + ".txt").read(); v = lambda k: int(re.search(rf" {k} (-?\d+)", l)[1]); z = unpack(open(name + ".signs", "rb").read()); rate, below = v("rate"), v("below"); print(f"{len(z) / rate:.2f} s, {rate} samples a second"); look(z, rate, below)
    if v("sure") < 70 or v("late") or v("full") or v("slips"): print(f"   CAREFUL: samples may be wrong (sure of the moment {v('sure')} %, {v('late')} late, {v('full')} bytes and {v('slips')} rounds lost)")
    convert(z, rate, below).tofile(name + ".i16"); sys.stdout.flush(); subprocess.run([sys.executable, H + "/hear.py", "file=" + name + ".i16", "mute=" + o.get("mute", "1")])
