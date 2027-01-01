#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Gives the G2 (or build/board) a recording over USB, has it decode it, and compares with the same receiver on this computer.  Nothing is transmitted.   put.py FILE.signs [PORT] [replay]
   replay: no comparison; the G2 goes through it at its own speed, as if it came from the chip, for a phone that listens"""
import os, subprocess, sys, time, zlib
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H + "/../tools"); from record import Ears
def load(g, d):
    g.say(f"load {len(d)}"); l = g.line(("room", "no: "), 5); t = time.time(); again = at = 0
    if not l or l.startswith("no"): sys.exit(l or "no answer")
    while at < len(d):
        b = d[at:at + 2048]; os.write(g.f, b"put %d %d %08x\n" % (at, len(b), zlib.crc32(b)) + b); l = g.line(("taken", "no: "), 3)
        if l == f"taken {at}": at += len(b)
        else:
            again += 1; time.sleep(.6)
            if again > 50: sys.exit("the pieces do not come through")
    print(f"{len(d)} bytes loaded in {time.time() - t:.1f} s, {again} pieces twice")
if __name__ == "__main__":
    d = open(sys.argv[1], "rb").read(); play = "replay" in sys.argv; g = Ears(next((a for a in sys.argv[2:] if a != "replay"), "/dev/ttyACM0")); load(g, d)
    if play: g.say("replay"); print(g.line(("replayed", "no"), len(d) / 1e5 + 5)); sys.exit()
    g.say("decode"); l = g.line(("decoded", "no"), 120); print(l); print(g.line(("cost", "no"), 5))
    r = subprocess.run([H + "/../build/hear", sys.argv[1]], capture_output=True); f = bytes.fromhex(r.stdout.decode().replace("\n", "")); ok = f" crc {zlib.crc32(f):08x} " in (l or ""); print("on this computer:", len(f) // 134, "frames, crc %08x:" % zlib.crc32(f), "the same" if ok else "DIFFERENT"); sys.exit(not ok)
