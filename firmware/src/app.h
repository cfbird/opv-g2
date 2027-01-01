// SPDX-License-Identifier: CERN-OHL-W-2.0
// What can be asked over USB, one line each.  Nothing is ever sent without being asked for, nor without a callsign, and the callsign in Morse follows every transmission.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include "hearer.h"
#include "phone.h"
struct Link { virtual int read() = 0; virtual bool waiting() { return false; } virtual void print(const char* s) = 0; virtual void bytes(const uint8_t*, uint32_t) {} virtual ~Link() {} };       // read: -1 if nothing is there
class App {
public:
    // Power of the SX1262 in dBm.  The amplifier adds 20 dB; 16 gives 35 dBm, more would only be distortion (https://wiki.uniteng.com/meshtastic/station-g2).  On ordinary USB (5 V) the amplifier has no supply, and very little comes out.
    static constexpr int LOWEST = -9, FREE = -5, HIGHEST = 16, COOL = 10, SECONDS = 250, HOT = 60, EAR = 30;      // above FREE only with yes; above COOL (1 watt) at most HOT seconds, because nobody has tried how warm it gets
    static constexpr int64_t PAUSE = 15000000, DUE = 440000000;               // the phone's callsign in Morse: after so long without talking, and at the latest after an over that ends so long after the last one.  The rule is 10 minutes: 440 s + 15 s pause + 120 s over + 14 s Morse
    App(Port& port, Link& l) : phone(port), p(port), r(port), link(l) {}
    Phone phone;
    uint32_t frequency() { return hz; }                                      // these two are for the other core as well
    int power() { return dbm; }
    /// The memory for the receiver, once and for good: later the phone's encrypted connections might leave no piece big enough
    bool reserve() { if (!home) home = p.fast(sizeof(opv::Hearer)); return home; }
    void hello() { say("Station G2, Opulent Voice sender. Nothing is sent until asked. help shows the commands.\n"); }
    void poll() { for (int c; (c = link.read()) >= 0;) { if (c == '\r') continue; if (c != '\n') { if (n < sizeof line - 1) line[n++] = char(c); else over = true; continue; } line[n] = 0; if (over) say("line too long\n"); else if (n) run(); n = 0; over = false; } talk(); follow(); if (listening && !n && p.now() > pause) ear(); }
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
    void say(const char* f, ...) __attribute__((format(printf, 2, 3))) { char b[400]; va_list v; va_start(v, f); vsnprintf(b, sizeof b, f, v); va_end(v); link.print(b); }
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
            if (frames) gone();                                              // whoever was talking is not heard from here on
            if (!call[0]) { phone.end(Phone::NO_CALL); return; }
            if (!r.begin(hz, dbm)) { r.p.reset(true); phone.end(Phone::CHIP); return; }
            const int most = limit() < Phone::LONGEST * 25 ? limit() : Phone::LONGEST * 25; const int64_t t = p.now(); phone.begin(id); phone.state = Phone::ON_AIR; Report o = sender::packets(r, phone, most); r.p.reset(true); last = p.now(); if (!owed) owed = t;
            drop(); phone.end(!o.chip ? Phone::CHIP : o.stopped ? Phone::STOPPED : o.frames >= most ? Phone::TIME_UP : Phone::GONE);
            say("phone: %d frames, %d late, at least %d us left, %d without sound%s%s\n", o.frames, o.late, o.least < 1 << 30 ? o.least : 0, int(phone.gaps), o.stopped ? ", stopped" : "", !o.chip ? ", THE CHIP DOES NOT ANSWER" : o.cut ? ", CUT" : ""); if (o.chip && last - owed > DUE) sign();
        } else if (owed && !phone.talking() && p.now() - last > PAUSE) sign();
    }
    void sign() { if (frames) gone(); const int before = phone.state; phone.state = Phone::CALLSIGN; const bool done = r.begin(hz, dbm) && name(); r.p.reset(true); if (done) owed = 0; else last = p.now(); phone.flush(); phone.state = before; }      // the frequency, power and callsign of the transmissions it belongs to: whatever changes them calls this first
    bool set(const char* s) { char c[10]; size_t l = strlen(s); if (l > 9) return false; for (size_t i = 0; i <= l; i++) c[i] = s[i] >= 'a' && s[i] <= 'z' ? char(s[i] - 32) : s[i]; uint8_t i6[6]; if (!opv::callsign(c, i6)) return false; if (owed && strcmp(c, call)) sign(); memcpy(id, i6, 6); memcpy(call, c, l + 1); phone.known = true; return true; }
    bool name() { int k = sender::morse(r, call, dbm); say(k > 0 ? "callsign sent, transmitter off\n" : k == 0 ? "callsign broken off with the button, transmitter off\n" : "THE CHIP DOES NOT ANSWER, held in reset\n"); return k >= 0; }
    // Receiving: the signs of I and Q as they come from the chip are kept in the G2's memory and then fetched in pieces.  The chip is tuned a sixteenth of the sample rate below the station, where the multiples that a one-bit signal has do no harm.
    struct Filter { int khz; uint8_t code; int step; };                      // width; its number in the data sheet; clocks (16 MHz) for one sample, as measured by sx1262-re (exp16_bits.py; its notes call the filters 0x12 and 0x11 156 and 312 kHz, in the data sheet they are 187.2 and 373.6)
    void record(double seconds, int khz) {
        static constexpr Filter F[] = { { 117, 0x0B, 64 }, { 187, 0x12, 40 }, { 234, 0x0A, 32 }, { 373, 0x11, 20 }, { 467, 0x09, 16 } }; const Filter* f = nullptr; for (auto& x : F) if (x.khz == khz) f = &x;
        if (!f) { say("no: filters are 117, 187, 234, 373 and 467 kHz\n"); return; }
        const int rate = 16000000 / f->step, below = rate / 16; heard = room = nullptr; have = 0;
        if (!r.begin(double(hz) - below, LOWEST)) { say("no: the radio chip is not ready (answers %d, errors %x)\n", r.ok, r.bad); r.p.reset(true); return; }
        const int before = phone.state; phone.state = Phone::LISTENING; r.listen(f->code); const double dbm_in = r.level(); r.pins();
        if (!r.ok) { r.p.reset(true); phone.state = before; say("no: the radio chip does not answer\n"); return; }
        say("listening for %.1f s: %d Hz, tuned %d Hz below, filter %d kHz, %d samples a second, %.1f dBm in the filter\n", seconds, int(hz), below, khz, rate, dbm_in); p.until(p.now() + 30000, false);              // so that the line gets out: USB sleeps while the G2 listens
        Signs s; heard = p.signs(uint32_t(seconds * rate / 4) * 4, f->step, s); r.p.reset(true); have = heard ? s.samples / 4 : 0; phone.flush(); phone.state = before;
        snprintf(about, sizeof about, "recorded: bytes %u rate %d below %d hz %d filter %d dbm %.1f late %u worst %u full %u slips %u phase %d sure %d before %u after %u tries %u%s%s\n", unsigned(have), rate, below, int(hz), khz, dbm_in, unsigned(s.late), unsigned(s.worst), unsigned(s.full), unsigned(s.slips), s.phase, s.sure, unsigned(s.before), unsigned(s.after), unsigned(s.tries), s.fault ? " FAULT " : "", s.fault ? s.fault : ""); say("%s", about);
    }
    void piece(uint32_t at, uint32_t n) {                                    // "piece AT COUNT CRC-32", then the bytes
        if (!heard || !n || n > 4096 || at >= have || n > have - at) { say("no: there are %u bytes, at most 4096 at a time\n", unsigned(have)); return; }
        uint32_t c = 0xFFFFFFFF; for (uint32_t i = 0; i < n; i++) { c ^= heard[at + i]; for (int b = 0; b < 8; b++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); }
        say("piece %u %u %08x\n", unsigned(at), unsigned(n), unsigned(~c)); link.bytes(heard + at, n);
    }
    // A recording from the computer: "load TOTAL", then "put AT COUNT CRC-32" with the bytes after each
    void load(uint32_t total) { have = 0; heard = room = p.room(total); have = room ? total : 0; say(room ? "room for %u bytes\n" : "no: not enough memory for %u bytes\n", unsigned(total)); snprintf(about, sizeof about, "loaded: bytes %u\n", unsigned(have)); }
    void put(uint32_t at, uint32_t n, uint32_t crc) {
        pause = p.now() + 300000;                                            // the next piece is on its way: listening in between would only take time
        const bool good = room && heard == room && n && n <= 4096 && at < have && n <= have - at; uint32_t c = 0xFFFFFFFF, k = 0; const int64_t t = p.now();
        while (k < n && k < 4096 && p.now() - t < 2000000) { const int x = link.read(); if (x < 0) { p.watch(); continue; } if (good) room[at + k] = uint8_t(x); k++; c ^= uint32_t(x); for (int b = 0; b < 8; b++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); }
        say(good && k == n && ~c == crc ? "taken %u\n" : "no: damaged, once more: %u\n", unsigned(at));
    }
    /// The recording through the G2's own receiver.  Says every frame, and how much of the time the processor was busy
    void decode(bool each) {
        drop();
        if (!have) { say("nothing recorded\n"); return; }
        if (!reserve()) { say("no: not enough memory (%u bytes)\n", unsigned(sizeof(opv::Hearer))); return; }
        opv::Hearer* h = new (home) opv::Hearer; h->tick = p.ticks(); uint32_t most = 0, crc = 0xFFFFFFFF; double sum[4] = {}; int64_t busy = 0; float search = 0, block = 0;
        for (uint32_t at = 0; at + opv::Hearer::BLOCK <= have; at += opv::Hearer::BLOCK) {
            uint8_t b[opv::Hearer::BLOCK]; memcpy(b, heard + at, sizeof b); const int64_t t = p.now();
            uint8_t out[2 * opv::FRAME]; int n = 0; h->block(b, [&](const uint8_t* f) { if (n < 2) memcpy(out + opv::FRAME * n++, f, opv::FRAME); }); const uint32_t took = uint32_t(p.now() - t); busy += took; if (took > most) most = took;
            sum[0] += h->cost.search; sum[1] += h->cost.filter; sum[2] += h->cost.symbols; sum[3] += h->cost.decode; search = std::max(search, float(h->cost.search)); block = std::max(block, float(h->cost.filter + h->cost.symbols)); p.watch();
            for (int i = 0; i < n; i++) { const uint8_t* f = out + opv::FRAME * i; for (int k = 0; k < opv::FRAME; k++) { crc ^= f[k]; for (int j = 0; j < 8; j++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0); } if (each) { char x[2 * opv::FRAME + 1]; for (int k = 0; k < opv::FRAME; k++) snprintf(x + 2 * k, 3, "%02X", f[k]); say("%s\n", x); } }
        }
        const auto& c = h->counts; const double s = c.blocks * .02; say("decoded: frames %u crc %08x offset %.0f Hz found %u starts %u tries %u, %.1f s of signal\n", unsigned(c.frames), unsigned(~crc), double(h->offset), unsigned(c.found), unsigned(c.starts), unsigned(c.tries), s);
        say("cost: %.1f %% of one core, longest block %u us of 20000; million cycles: search %.1f filter %.1f symbols %.1f decoder %.1f; one search %.3f, one block followed %.3f, one frame %.3f; %u bytes of memory\n", s > 0 ? busy / s / 1e4 : 0., unsigned(most), sum[0] / 1e6, sum[1] / 1e6, sum[2] / 1e6, sum[3] / 1e6, search / 1e6, block / 1e6, c.tries ? sum[3] / 1e6 / c.tries : 0., unsigned(sizeof(opv::Hearer)));
        h->~Hearer();
    }
    /// The recording once more, as slowly as it was made, as if it came from the chip: for the phone, and for whoever wants to try it without a transmitter
    void replay() {
        drop(); if (!have) { say("nothing recorded\n"); return; }
        if (!reserve()) { say("no: not enough memory (%u bytes)\n", unsigned(sizeof(opv::Hearer))); return; }
        hearer = new (home) opv::Hearer; quiet = 0; Live l(*this, *hearer); const int64_t t = p.now(); uint32_t at = 0; bool stopped = false;
        for (; at + opv::Hearer::BLOCK <= have && !stopped; at += opv::Hearer::BLOCK) { uint8_t b[opv::Hearer::BLOCK]; memcpy(b, heard + at, sizeof b); l.block(b); p.until(t + int64_t(l.blocks) * 20000, false); p.watch(); stopped = link.waiting() || phone.wants() || p.stop(); }
        drop(); say("replayed: %.1f s%s\n", l.blocks * .02, stopped ? ", stopped" : "");
    }
    // Listening without an end, until something is typed, the phone's button is pressed, or the callsign in Morse is due.  block() and enough() run on the other core, while this one does nothing but collect samples
    struct Live : Listening {
        App& a; opv::Hearer& h; uint32_t blocks = 0, most = 0; int64_t busy = 0; explicit Live(App& x, opv::Hearer& y) : a(x), h(y) {}
        void block(const uint8_t* b) override {
            const int64_t t = a.p.now(); h.block(b, [&](const uint8_t* f) { a.hear(f); }); if (++a.quiet > 25 && a.frames) a.gone(); blocks++; const uint32_t d = uint32_t(a.p.now() - t); busy += d; if (d > most) most = d;
        }
        bool asked = false; bool enough() override { return asked = a.link.waiting() || a.phone.wished() || a.phone.wants() || (a.owed && !a.phone.talking() && a.p.now() - a.last > PAUSE) || a.phone.speaker.on != a.wanted; }
    };
    void hear(const uint8_t* f) {
        char c[10]; opv::station(f, c); quiet = 0;
        if (!frames) { sounds = 0; strcpy(from, c); say("hearing %s\n", c); tell(Heard::BEGIN); } else if (strcmp(c, from) && !strcmp(c, before)) { strcpy(from, c); tell(Heard::BEGIN); }      // two in a row: the first may have been damaged
        strcpy(before, c); frames++; Heard h = {}; h.kind = Heard::SOUND; if (opv::sound(f, h.sound, h.n)) { sounds++; phone.speaker.put(h); }
        if (all) { char x[2 * opv::FRAME + 1]; for (int i = 0; i < opv::FRAME; i++) snprintf(x + 2 * i, 3, "%02X", f[i]); say("%s\n", x); }
    }
    void tell(Heard::Kind k) { Heard h = {}; h.kind = k; strcpy(h.from, from); h.n = frames; h.sounds = sounds; phone.speaker.put(h); }
    void gone() { say("%s: %u frames, %u with sound, %+.0f Hz\n", from, unsigned(frames), unsigned(sounds), double(hearer->offset)); tell(Heard::END); frames = 0; }
    void drop() { if (frames) gone(); if (hearer) { hearer->~Hearer(); hearer = nullptr; } }
    // Who wants it: somebody at the computer (typed), the phone (speaker.on), or both.  "quiet", the button and faults end it for both, the phone only for itself
    void listen(bool by, bool each) { close(); typed = by; all = each; total = {}; quiet = 0; listening = true; say("listening on %.4f MHz until told: quiet (%u bytes of memory free)\n", hz / 1e6, unsigned(p.left())); }
    void follow() { const bool w = phone.speaker.on; if (w == wanted) return; wanted = w; if (w && frames) tell(Heard::BEGIN); if (w && !listening) listen(false, false); else if (!w && !typed) close(); }
    void ear() {
        if (!hearer) { if (!reserve()) { say("no: not enough memory (%u bytes)\n", unsigned(sizeof(opv::Hearer))); hush(); return; } hearer = new (home) opv::Hearer; }
        const bool good = r.begin(double(hz) - 25000, LOWEST); if (good) { r.listen(0x12); level = r.level(); r.pins(); }
        if (!good || !r.ok) { r.p.reset(true); say("no: the radio chip does not answer\n"); hush(); return; }
        hearer->restart(); Signs s; Live l(*this, *hearer); p.live(40, l, s); r.p.reset(true); total.blocks += l.blocks; total.busy += l.busy; total.most = std::max(total.most, l.most); total.late += s.late; total.full += s.full; total.slips += s.slips;
        if (s.fault) { say("no: %s\n", s.fault); hush(); }
        else if (!l.asked && s.samples < 0xFFFFFFFC) hush();                 // the button; without it, it was the end of the count after three hours
    }
    void hush() { close(); phone.speaker.on = false; wanted = false; }
    void close() {
        if (!listening) return;
        listening = false; drop(); const double t = total.blocks * .02; say("listened for %.1f s, %.1f dBm in the filter: %.1f %% of one core, longest block %u us of 20000, %u late, %u bytes and %u rounds lost\n", t, level, t > 0 ? double(total.busy) / t / 1e4 : 0., unsigned(total.most), unsigned(total.late), unsigned(total.full), unsigned(total.slips));
    }
    static bool number(const char* s, double& v) { char* e; v = strtod(s, &e); return e != s && !*e && std::isfinite(v); }
    void run() {
        char* w[5] = {}; int k = 0; for (char* s = strtok(line, " "); s && k < 5; s = strtok(nullptr, " ")) w[k++] = s;
        if (!k) return;
        auto is = [&](int i, const char* s) { return w[i] && !strcmp(w[i], s); }; double v; if (owed && (is(0, "freq") || is(0, "power") || is(0, "test") || is(0, "frames") || is(0, "record") || is(0, "load") || is(0, "put") || is(0, "decode") || is(0, "replay"))) sign();      // whatever changes what it belongs to, or takes long
        if (is(0, "freq") || is(0, "test") || is(0, "frames") || is(0, "record")) drop();
        if (is(0, "call") && k == 2) { if (set(w[1])) say("callsign %s\n", call); else say("no such callsign\n"); }
        else if (is(0, "freq") && k == 2 && number(w[1], v)) { if (!(v >= 902.1 && v <= 927.9)) { say("no: 902.1 to 927.9 MHz\n"); return; } hz = uint32_t(v * 1e6 + .5); say("%.4f MHz\n", v); }
        else if (is(0, "power") && (k == 2 || (k == 3 && is(2, "yes"))) && number(w[1], v)) { if (!(v >= LOWEST && v <= HIGHEST) || v != int(v)) say("no: %d to %d dBm\n", LOWEST, HIGHEST); else if (v > FREE && k == 2) say("above %d dBm add yes: the amplifier would make about %d dBm of it. Is there an antenna, and what is near it?\n", FREE, int(v) + 20 > 35 ? 35 : int(v) + 20); else { dbm = int(v); say("%d dBm at the chip\n", int(dbm)); } }
        else if (is(0, "test") && (k == 2 || (k == 3 && is(2, "endless"))) && number(w[1], v)) { if (!(v >= .1 && v * 25 <= limit())) { say("no: 0.1 to %d seconds at this power\n", limit() / 25); return; } if (!ready()) return; int m = int(v * 25 + .5); Tests s(*this, uint32_t(m)); send(s, k == 3, m); }
        else if (is(0, "frames") && (k == 1 || (k == 2 && is(1, "endless")))) { if (!ready()) return; say("go\n"); Frames s(*this); send(s, k == 2, limit()); say("%d frames taken, %s\n", s.good, s.end); while (link.read() >= 0) {} }
        else if (is(0, "record") && (k == 2 || (k == 3 && atoi(w[2]) > 0)) && number(w[1], v)) { if (!(v >= .1 && v <= EAR)) { say("no: 0.1 to %d seconds\n", EAR); return; } record(v, k == 3 ? atoi(w[2]) : 187); }
        else if (is(0, "recorded") && k == 1) say("%s", have ? about : "nothing recorded\n");
        else if (is(0, "piece") && k == 3) piece(uint32_t(strtoul(w[1], nullptr, 10)), uint32_t(strtoul(w[2], nullptr, 10)));
        else if (is(0, "listen") && (k == 1 || (k == 2 && is(1, "all")))) listen(true, k == 2);
        else if (is(0, "quiet") && k == 1) { if (listening || phone.speaker.on) hush(); else say("not listening\n"); }
        else if (is(0, "load") && k == 2 && number(w[1], v) && v >= 1 && v <= 7500000) load(uint32_t(v));
        else if (is(0, "put") && k == 4) put(uint32_t(strtoul(w[1], nullptr, 10)), uint32_t(strtoul(w[2], nullptr, 10)), uint32_t(strtoul(w[3], nullptr, 16)));
        else if (is(0, "decode") && (k == 1 || (k == 2 && is(1, "all")))) decode(k == 2);
        else if (is(0, "replay") && k == 1) replay();
        else if (is(0, "id") && k == 1) { if (frames) gone(); if (ready()) { if (name()) owed = 0; r.p.reset(true); } }
        else if (is(0, "status") && k == 1) { bool good = r.begin(hz, dbm); say("callsign %s, %.4f MHz, %d dBm at the chip, radio chip %s (errors %x)\n", call[0] ? call : "none", hz / 1e6, int(dbm), good ? "ready" : "NOT READY", r.bad); r.p.reset(true); }
        else say("call N0CALL | freq 925.1 | power -9 | status | test SECONDS [endless] | frames [endless] | id | record SECONDS [FILTER] | recorded | piece AT COUNT | load TOTAL | put AT COUNT CRC | decode [all] | replay | listen [all] | quiet      The button, or in a test any key, stops.\n");
    }
    const uint8_t* heard = nullptr; uint8_t* room = nullptr; uint32_t have = 0; char about[300] = "";      // the last recording
    bool listening = false, typed = false, wanted = false, all = false; void* home = nullptr; opv::Hearer* hearer = nullptr; double level = 0; uint32_t quiet = 0, frames = 0, sounds = 0; char from[10] = "", before[10] = "";      // quiet: blocks since the last frame;  frames: of this transmission
    struct Total { uint32_t blocks = 0, most = 0, late = 0, full = 0, slips = 0; int64_t busy = 0; } total;
    Port& p; Radio r; Link& link; char line[80]; size_t n = 0; bool over = false; char call[10] = ""; uint8_t id[6] = {}; std::atomic<uint32_t> hz { 925100000 }; std::atomic<int> dbm { LOWEST }; int64_t pause = 0, owed = 0, last = 0;      // when the phone's first transmission without a callsign in Morse began; when its last one ended
};
