#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-W-2.0
"""Tests page.html in Chromium: a stand-in for the G2 serves it, a sound file is the microphone, a script presses the button.   page.py SPEECH.opv CHANNEL"""
import base64, hashlib, os, socket, ssl, struct, subprocess, sys, tempfile, threading, time, shutil
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../tools")); import where; where.gse(); import numpy as np, speech
H = os.path.dirname(os.path.abspath(__file__)); W = os.path.expanduser("~/snap/chromium/common/g2test"); os.makedirs(W, exist_ok=True); wav = W + "/mic.wav"; d = speech.Decoder(); src = np.concatenate([d.decode(x) for x in speech.load(sys.argv[1])[int(sys.argv[2]) - 1]]); speech.wav(wav, src)
PRESS = b"""<script>const go=(n)=>document.getElementById("talk").dispatchEvent(new PointerEvent(n,{pointerId:1,bubbles:true,cancelable:true}));document.getElementById("call").value="n0call";document.getElementById("start").click();
let k=setInterval(()=>{if(document.getElementById("talk").disabled)return;clearInterval(k);setTimeout(()=>go("pointerdown"),500);setTimeout(()=>go("pointerup"),6500);setTimeout(()=>ws.send("done "+document.getElementById("say").textContent+" | "+document.getElementById("facts").textContent),7500)},100);setTimeout(()=>ws.send("done late: "+document.getElementById("say").textContent),20000)</script>"""
log = []; sound = []; done = threading.Event(); held = False
def serve(s):
    global held
    try:
        r = b""
        while b"\r\n\r\n" not in r:
            x = s.recv(4096)
            if not x: return
            r += x
        if b"GET /ws" not in r:
            p = open(H + "/../firmware/src/page.html", "rb").read() + PRESS if r.startswith(b"GET / ") else b""; s.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(p) + p); return
        k = [l.split(b": ")[1] for l in r.split(b"\r\n") if l.lower().startswith(b"sec-websocket-key")][0]; s.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + base64.b64encode(hashlib.sha1(k + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest()) + b"\r\n\r\n")
        f = s.makefile("rb")
        while True:
            a, b = f.read(2); n = b & 127; n = struct.unpack(">H", f.read(2))[0] if n == 126 else n; m = f.read(4); v = bytes(x ^ m[i % 4] for i, x in enumerate(f.read(n))); t = time.time()
            if a & 15 == 2: sound.append((t, v, held)); continue
            if a & 15 == 8: return
            v = v.decode()
            if v != "?": log.append((round(t, 2), v))
            if v in "01": held = v == "1"
            if v.startswith("done"): done.set()
            j = b'{"state":%d,"sent":%d,"gaps":0,"hz":925100000,"dbm":-9}' % (held, len(sound)); s.sendall(bytes([0x81, len(j)]) + j)
    except (OSError, ValueError, ssl.SSLError): pass
    finally: s.close()
def listen():
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); D = os.path.expanduser("~/.config/g2-opv/"); c.load_cert_chain(D + "cert.pem", D + "key.pem"); l = socket.create_server(("127.0.0.1", 8443))
    while True:
        s, _ = l.accept()
        def one(s=s):
            try: serve(c.wrap_socket(s, server_side=True))
            except OSError: pass
        threading.Thread(target=one, daemon=True).start()
threading.Thread(target=listen, daemon=True).start()
p = subprocess.Popen(["chromium", "--headless=new", "--no-first-run", "--user-data-dir=" + W + "/profile", "--ignore-certificate-errors", "--autoplay-policy=no-user-gesture-required", "--use-fake-device-for-media-stream", "--use-fake-ui-for-media-stream", "--use-file-for-fake-audio-capture=" + wav, "https://127.0.0.1:8443/"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
done.wait(45); p.terminate(); p.wait(10); print("messages:", log); S = [x for _, x, _ in sound]; t = np.array([x for x, _, _ in sound]); print(len(S), "sound packets, sizes", sorted({len(x) for x in S}), ", outside the press:", sum(not h for _, _, h in sound))
if len(S) > 50:
    print("40 ms apart: %.2f ms on average, longest wait %.0f ms" % (np.diff(t).mean() * 1e3, np.diff(t).max() * 1e3)); d = speech.Decoder(); y = np.concatenate([d.decode(x) for x in S]).astype(float)
    e = lambda v: np.sqrt((v[:len(v) // 480 * 480].reshape(-1, 480) ** 2).mean(1)); a, b = e(y), e(np.tile(src, 4).astype(float)); a = a - a.mean(); c = [np.dot(a, b[i:i + len(a)] - b[i:i + len(a)].mean()) / np.sqrt(np.dot(a, a) * ((b[i:i + len(a)] - b[i:i + len(a)].mean()) ** 2).sum()) for i in range(len(b) - len(a))]; print("loudness over time matches the original to %.2f (1 = the same)" % max(c)); speech.wav(W + "/heard.wav", y.clip(-32768, 32767))
