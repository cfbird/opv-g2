#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Talks to the Station G2 with our firmware.
   g2.py [port=/dev/ttyACM0] "call N0CALL" "freq 925.1" "test 5"          commands, one after the other; prints the answers
   g2.py listen                                                            who is heard, until Ctrl-C
   g2.py "call N0CALL" frames=FILE [endless=1]                             sends the 134-byte Opulent Voice frames in FILE at their own speed, 25 a second"""
import os, select, sys, termios, time, tty
def crc(b):
    k = 0xFFFF
    for x in b:
        k ^= x << 8
        for _ in range(8): k = (k << 1 ^ (0x1021 if k & 0x8000 else 0)) & 0xFFFF
    return k
def packet(f): return b"\xa5" + f + crc(f).to_bytes(2, "big")
class G2:
    def __init__(self, port):
        self.f = os.open(port, os.O_RDWR | os.O_NOCTTY); tty.setraw(self.f); a = termios.tcgetattr(self.f); a[2] &= ~termios.HUPCL; termios.tcsetattr(self.f, termios.TCSANOW, a); self.text = b""; self.listen(.3)
    def listen(self, t, until=None):
        """Collects the answer for t seconds, or until one of the words in it has come with the rest of its line"""
        e = time.time() + t; got = b""
        while (d := e - time.time()) > 0:
            if select.select([self.f], [], [], d)[0]:
                x = os.read(self.f, 4096); got += x; sys.stdout.write(x.decode(errors="replace")); sys.stdout.flush()
                if until and any(u in l for l in got.split(b"\n")[:-1] for u in until): break
        return got
    def ask(self, c):
        print(">", c); os.write(self.f, c.encode() + b"\n"); w = c.split()[0]
        if w == "listen":
            try: return self.listen(1e9, (b"no: ",))
            except KeyboardInterrupt: os.write(self.f, b"quiet\n"); return self.listen(3, (b"listened for", b"radio chip"))
        long = w in ("test", "id"); return self.listen(300 if long else 3, (b"transmitter off", b"NOT ANSWER", b"no: ", b"held in reset", b" 0 frames") if long else (b"\n",) if w != "status" else (b"radio chip",))
    def frames(self, data, endless=False, ahead=8):
        F = [data[i:i + 134] for i in range(0, len(data) - 133, 134)]; print(f"> {len(F)} frames, {len(F) / 25:.1f} s"); os.write(self.f, b"frames endless\n" if endless else b"frames\n")
        if b"go" not in self.listen(3, (b"go", b"no: ")): return
        t = time.time()
        for k, f in enumerate(F):
            if (d := t + (k - ahead) / 25 - time.time()) > 0 and b"frames taken" in self.listen(d, (b"frames taken",)): return      # it has stopped
            os.write(self.f, packet(f))
        os.write(self.f, b"\x04"); self.listen(ahead / 25 + 30, (b"frames taken",))
if __name__ == "__main__":
    o = dict(x.split("=", 1) for x in sys.argv[1:] if "=" in x); g = G2(o.get("port", "/dev/ttyACM0"))
    for c in (x for x in sys.argv[1:] if "=" not in x): g.ask(c)
    if "frames" in o: g.frames(open(o["frames"], "rb").read(), o.get("endless") == "1")
