// SPDX-License-Identifier: CERN-OHL-W-2.0
// What can be asked over USB, one line each.  Nothing is ever sent without being asked for, nor without a callsign, and the callsign in Morse follows every transmission.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include "phone.h"
struct Link { virtual int read() = 0; virtual void print(const char* s) = 0; virtual ~Link() {} };       // read: -1 if nothing is there
class App {
public:
    // Power of the SX1262 in dBm.  The amplifier adds 20 dB; 16 gives 35 dBm, more would only be distortion (https://wiki.uniteng.com/meshtastic/station-g2).  On ordinary USB (5 V) the amplifier has no supply, and very little comes out.
    static constexpr int LOWEST = -9, FREE = -5, HIGHEST = 16, COOL = 10, SECONDS = 250, HOT = 60;      // above FREE only with yes; above COOL (1 watt) at most HOT seconds, because nobody has tried how warm it gets
    static constexpr int64_t PAUSE = 15000000, DUE = 440000000;               // the phone's callsign in Morse: after so long without talking, and at the latest after an over that ends so long after the last one.  The rule is 10 minutes: 440 s + 15 s pause + 120 s over + 14 s Morse
    App(Port& port, Link& l) : phone(port), p(port), r(port), link(l) {}
    Phone phone;
    uint32_t frequency() { return hz; }                                      // these two are for the other core as well
    int power() { return dbm; }
    void hello() { say("Station G2, Opulent Voice sender. Nothing is sent until asked. help shows the commands.\n"); }
    void poll() { for (int c; (c = link.read()) >= 0;) { if (c == '\r') continue; if (c != '\n') { if (n < sizeof line - 1) line[n++] = char(c); else over = true; continue; } line[n] = 0; if (over) say("line too long\n"); else if (n) run(); n = 0; over = false; } talk(); }
private:
    struct Tests : Source { App& a; uint32_t left, number = 0; Tests(App& x, uint32_t f) : a(x), left(f) {} bool next(uint8_t* f) override { if (!left || a.link.read() >= 0) return false; left--; opv::test(a.id, number++, f); return true; } };
    // Frames from USB: 0xA5, 134 bytes, CRC-16 (CCITT, first byte high).  0x04 ends it, and so do 0.5 seconds of silence.
    struct Frames : Source {
        App& a; int good = 0; const char* end = "end"; explicit Frames(App& x) : a(x) {}
        int byte() { int64_t t = a.p.now() + 500000; int c; while ((c = a.link.read()) < 0) { a.p.watch(); if (a.p.now() > t || a.p.stop()) return -1; } return c; }
        bool next(uint8_t* f) override {
            int c = byte(); if (c != 0xA5) { end = c == 4 ? "end" : c < 0 ? "nothing came any more" : "not a frame"; return false; }
            unsigned k = 0xFFFF; for (int i = 0; i < opv::FRAME + 2; i++) { if ((c = byte()) < 0) { end = "half a frame"; return false; } if (i < opv::FRAME) f[i] = uint8_t(c); k ^= unsigned(c) << 8; for (int b = 0; b < 8; b++) k = (k << 1 ^ (k & 0x8000 ? 0x1021 : 0)) & 0xFFFF; }
            if (k) { end = "damaged frame"; return false; }
            if (memcmp(f, a.id, 6)) { end = "another station's callsign in the frame"; return false; }
            good++; return true;
        }
    };
    void say(const char* f, ...) __attribute__((format(printf, 2, 3))) { char b[200]; va_list v; va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v); link.print(b); }
    bool ready() {
        if (!call[0]) { say("no: give your callsign first (call N0CALL)\n"); return false; }
        if (!r.begin(hz, dbm)) { say("no: the radio chip is not ready (answers %d, errors %x)\n", r.ok, r.bad); r.p.reset(true); return false; }
        return true;
    }
    int limit() { return (dbm > COOL ? HOT : SECONDS) * 25; }
    void send(Source& s, bool endless, int most) {
        say("sending: %.4f MHz, %d dBm at the chip, about %d with the amplifier, %s\n", hz / 1e6, int(dbm), dbm + 20 > 35 ? 35 : dbm + 20, endless ? "endless" : "packets"); Report o = endless ? sender::endless(r, s, most) : sender::packets(r, s, most);
        say("%d frames, %d late, at least %d %s left%s%s\n", o.frames, o.late, o.least < 1 << 30 ? o.least : 0, endless ? "bytes" : "us", o.stopped ? ", stopped" : "", !o.chip ? ", THE CHIP DOES NOT ANSWER, held in reset" : o.only255 ? ", ENDED TOO SOON: this chip does not go on after 255 bytes" : o.cut ? ", CUT" : "");
        if (o.chip && o.frames) name();
        r.p.reset(true);
    }
    void talk() {
        if (const char* c = phone.wished()) { if (!set(c)) phone.state = Phone::NO_CALL; else phone.state = Phone::IDLE; phone.granted(); }
        if (phone.wants()) {
            if (!call[0]) { phone.end(Phone::NO_CALL); return; }
            if (!r.begin(hz, dbm)) { r.p.reset(true); phone.end(Phone::CHIP); return; }
            const int most = limit() < Phone::LONGEST * 25 ? limit() : Phone::LONGEST * 25; const int64_t t = p.now(); phone.begin(id); phone.state = Phone::ON_AIR; Report o = sender::packets(r, phone, most); r.p.reset(true); last = p.now(); if (!owed) owed = t;
            phone.end(!o.chip ? Phone::CHIP : o.stopped ? Phone::STOPPED : o.frames >= most ? Phone::TIME_UP : Phone::GONE);
            say("phone: %d frames, %d late, at least %d us left, %d without sound%s%s\n", o.frames, o.late, o.least < 1 << 30 ? o.least : 0, int(phone.gaps), o.stopped ? ", stopped" : "", !o.chip ? ", THE CHIP DOES NOT ANSWER" : o.cut ? ", CUT" : ""); if (o.chip && last - owed > DUE) sign();
        } else if (owed && !phone.talking() && p.now() - last > PAUSE) sign();
    }
    void sign() { const int before = phone.state; phone.state = Phone::CALLSIGN; const bool done = r.begin(hz, dbm) && name(); r.p.reset(true); if (done) owed = 0; else last = p.now(); phone.flush(); phone.state = before; }      // the frequency, power and callsign of the transmissions it belongs to: whatever changes them calls this first
    bool set(const char* s) { char c[10]; size_t l = strlen(s); if (l > 9) return false; for (size_t i = 0; i <= l; i++) c[i] = s[i] >= 'a' && s[i] <= 'z' ? char(s[i] - 32) : s[i]; uint8_t i6[6]; if (!opv::callsign(c, i6)) return false; if (owed && strcmp(c, call)) sign(); memcpy(id, i6, 6); memcpy(call, c, l + 1); phone.known = true; return true; }
    bool name() { int k = sender::morse(r, call, dbm); say(k > 0 ? "callsign sent, transmitter off\n" : k == 0 ? "callsign broken off with the button, transmitter off\n" : "THE CHIP DOES NOT ANSWER, held in reset\n"); return k >= 0; }
    static bool number(const char* s, double& v) { char* e; v = strtod(s, &e); return e != s && !*e && std::isfinite(v); }
    void run() {
        char* w[5] = {}; int k = 0; for (char* s = strtok(line, " "); s && k < 5; s = strtok(nullptr, " ")) w[k++] = s;
        if (!k) return;
        auto is = [&](int i, const char* s) { return w[i] && !strcmp(w[i], s); }; double v; if (owed && (is(0, "freq") || is(0, "power") || is(0, "test") || is(0, "frames"))) sign();
        if (is(0, "call") && k == 2) { if (set(w[1])) say("callsign %s\n", call); else say("no such callsign\n"); }
        else if (is(0, "freq") && k == 2 && number(w[1], v)) { if (!(v >= 902.1 && v <= 927.9)) { say("no: 902.1 to 927.9 MHz\n"); return; } hz = uint32_t(v * 1e6 + .5); say("%.4f MHz\n", v); }
        else if (is(0, "power") && (k == 2 || (k == 3 && is(2, "yes"))) && number(w[1], v)) { if (!(v >= LOWEST && v <= HIGHEST) || v != int(v)) say("no: %d to %d dBm\n", LOWEST, HIGHEST); else if (v > FREE && k == 2) say("above %d dBm add yes: the amplifier would make about %d dBm of it. Is there an antenna, and what is near it?\n", FREE, int(v) + 20 > 35 ? 35 : int(v) + 20); else { dbm = int(v); say("%d dBm at the chip\n", int(dbm)); } }
        else if (is(0, "test") && (k == 2 || (k == 3 && is(2, "endless"))) && number(w[1], v)) { if (!(v >= .1 && v * 25 <= limit())) { say("no: 0.1 to %d seconds at this power\n", limit() / 25); return; } if (!ready()) return; int m = int(v * 25 + .5); Tests s(*this, uint32_t(m)); send(s, k == 3, m); }
        else if (is(0, "frames") && (k == 1 || (k == 2 && is(1, "endless")))) { if (!ready()) return; say("go\n"); Frames s(*this); send(s, k == 2, limit()); say("%d frames taken, %s\n", s.good, s.end); while (link.read() >= 0) {} }
        else if (is(0, "id") && k == 1) { if (ready()) { name(); r.p.reset(true); } }
        else if (is(0, "status") && k == 1) { bool good = r.begin(hz, dbm); say("callsign %s, %.4f MHz, %d dBm at the chip, radio chip %s (errors %x)\n", call[0] ? call : "none", hz / 1e6, int(dbm), good ? "ready" : "NOT READY", r.bad); r.p.reset(true); }
        else say("call N0CALL | freq 925.1 | power -9 | status | test SECONDS [endless] | frames [endless] | id      The button, or in a test any key, stops.\n");
    }
    Port& p; Radio r; Link& link; char line[80]; size_t n = 0; bool over = false; char call[10] = ""; uint8_t id[6] = {}; std::atomic<uint32_t> hz { 925100000 }; std::atomic<int> dbm { LOWEST }; int64_t owed = 0, last = 0;      // when the phone's first transmission without a callsign in Morse began; when its last one ended
};
