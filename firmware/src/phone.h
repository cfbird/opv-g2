// SPDX-License-Identifier: CERN-OHL-W-2.0
// Somebody talks into a phone: 80 bytes of Opus every 40 ms come in over Wi-Fi (web.h) and go out as Opulent Voice frames.
// web.h's task calls press, sound and wish; the radio's loop everything else.  Between them is a ring with one writer and one reader.
#pragma once
#include <atomic>
#include "sender.h"
namespace opv {
constexpr int SOUND = 80;
/// As in the Opulent Voice protocol 1.1: station, token, 3 bytes in reserve; then COBS(IP(UDP(RTP(sound)))) and a zero
inline void voice(const uint8_t* station, uint32_t n, const uint8_t* sound, uint8_t* f) {
    test(station, 0, f); uint8_t d[40 + SOUND] = { 0x45, 0xB8, 0, sizeof d, uint8_t(n >> 8), uint8_t(n), 0x40, 0, 64, 17, 0, 0, 192, 0, 2, 1, 192, 0, 2, 255 };
    unsigned s = 0; for (int i = 0; i < 20; i += 2) s += unsigned(d[i] << 8 | d[i + 1]);
    s = (s & 0xFFFF) + (s >> 16); s = ~(s + (s >> 16)) & 0xFFFF; d[10] = uint8_t(s >> 8); d[11] = uint8_t(s);
    const uint32_t t = 1920 * n; const uint8_t u[20] = { 0xE0, 0x1D, 0xE0, 0x1D, 0, 20 + SOUND, 0, 0, 0x80, 96, uint8_t(n >> 8), uint8_t(n), uint8_t(t >> 24), uint8_t(t >> 16), uint8_t(t >> 8), uint8_t(t), station[2], station[3], station[4], station[5] };
    memcpy(d + 20, u, 20); memcpy(d + 40, sound, SOUND);
    uint8_t* o = f + 12; int mark = 0, k = 1; for (uint8_t x : d) { if (x) o[k++] = x; else { o[mark] = uint8_t(k - mark); mark = k++; } } o[mark] = uint8_t(k - mark); o[k++] = 0;
    static_assert(12 + 1 + sizeof d + 1 == FRAME, "a frame is full");
}
}
namespace opv {
/// The sound in a frame, if there is any and it came through: 80 bytes, and n counts the frames of the transmission
inline bool sound(const uint8_t* f, uint8_t* s, uint32_t& n) {
    uint8_t d[40 + SOUND + 1]; int k = 0; const uint8_t* p = f + 12; const uint8_t* const end = f + FRAME;      // COBS
    while (p < end && *p) { const int m = *p++; for (int i = 1; i < m; i++) { if (p >= end || !*p || k > 40 + SOUND) return false; d[k++] = *p++; } if (m < 255 && p < end && *p) { if (k > 40 + SOUND) return false; d[k++] = 0; } }
    if (k != 40 + SOUND) return false;
    unsigned c = 0; for (int i = 0; i < 20; i += 2) c += unsigned(d[i] << 8 | d[i + 1]);
    c = (c & 0xFFFF) + (c >> 16); if (((c + (c >> 16)) & 0xFFFF) != 0xFFFF || d[24] || d[25] != 20 + SOUND || d[28] != 0x80) return false;
    n = (uint32_t(d[32]) << 24 | uint32_t(d[33]) << 16 | uint32_t(d[34]) << 8 | d[35]) / 1920; memcpy(s, d + 40, SOUND); return true;
}
}
/// What the receiver hears, on its way to the phone.  One writer at a time (whoever decodes), one reader (web.h's task)
struct Heard { enum Kind : uint8_t { BEGIN, SOUND, END } kind; char from[10]; uint32_t n, sounds; uint8_t sound[opv::SOUND]; };      // n: the number of the sound; at the END all frames, and sounds those with sound in them
class Speaker {
public:
    static constexpr uint32_t ROOM = 32;
    std::atomic<bool> on { false };                                          // the phone wants to hear; whatever ends the listening clears it
    void (*bell)() = nullptr;                                                // rung for the reader
    void put(const Heard& h) { if (!on) return; const uint32_t k = head; if (k - tail < ROOM) { ring[k % ROOM] = h; head = k + 1; } if (bell) bell(); }      // full: the phone has not taken anything for more than a second
    bool get(Heard& h) { const uint32_t k = tail; if (k == head) return false; h = ring[k % ROOM]; tail = k + 1; return true; }
private:
    Heard ring[ROOM]; std::atomic<uint32_t> head { 0 }, tail { 0 };
};
class Phone : public Source {
public:
    Speaker speaker;
    static constexpr int ROOM = 32, FIRST = 4, MANY = 10, SILENT = 400, LONGEST = 120;      // frames: ring, collected before the start (160 ms), more than that waiting: one is skipped;  ms without sound: the phone is gone;  s: longest transmission
    enum State { IDLE, ON_AIR, CALLSIGN, TIME_UP, NO_CALL, CHIP, STOPPED, GONE, LISTENING };
    explicit Phone(Port& port) : p(port) {}
    // from the phone; ms: the same clock as Port::now(), but read by the caller, whose task is another
    void press(bool on, uint32_t ms) { if (on && !held) { last = ms; from = uint32_t(head); presses = presses + 1; } held = on; }
    bool sound(const uint8_t* d, int n, uint32_t ms) { if (!held || n != opv::SOUND) return false; last = ms; uint32_t h = head; if (h - tail >= uint32_t(ROOM)) return false; memcpy(ring[h % ROOM], d, opv::SOUND); head = h + 1; return true; }
    void wish(const char* c) { if (asked) return; strncpy(call, c, sizeof call - 1); asked = true; }
    // for the phone
    std::atomic<int> state { IDLE }, sent { 0 }, gaps { 0 };
    std::atomic<bool> known { false };                                       // a callsign is set
    // the radio's side
    const char* wished() { return asked ? call : nullptr; }
    void granted() { asked = false; }
    bool wants() {                                                           // time to switch the transmitter on?
        const uint32_t h = head; if (!held) { tail = h; return false; }      // the order matters: ring, button, number, the other way round than in press() and sound().  So nothing of a new press is thrown away
        const uint32_t k = presses; if (k == spent) { tail = h; return false; }
        if (late()) { tail = h; spent = k; return false; }
        const uint32_t f = from; if (int32_t(f - tail) > 0) tail = f;        // what is left of an earlier press does not go out with this one
        if (int(head - tail) < FIRST) return false;
        used = k; return true;
    }
    void flush() { tail = uint32_t(head); }
    bool talking() { return held && presses != spent; }
    void begin(const uint8_t* id) { station = id; sent = 0; gaps = 0; }
    void end(int why) { const uint32_t h = head; const bool same = held && presses == used; if (same) { spent = used; tail = h; } state = same || why == CHIP ? why : IDLE; }      // still the same press: only after letting go again.  Somebody who has let go and pressed again meanwhile is not held up
    bool next(uint8_t* f) override {
        const uint32_t k = presses; if (held) used = k;
        while (int(head - tail) > MANY) { tail = tail + 1; number++; }
        if (tail != head) { opv::voice(station, number++, ring[tail % ROOM], f); tail = tail + 1; sent = sent + 1; return true; }
        if (!held || late()) return false;
        opv::test(station, 0, f); memset(f + 12, 0, opv::FRAME - 12); number++; sent = sent + 1; gaps = gaps + 1; return true;      // nothing has come in time: a frame without sound, so that the receiver stays with us
    }
private:
    bool late() { return int32_t(uint32_t(p.now() / 1000) - last) > SILENT; }
    Port& p; uint8_t ring[ROOM][opv::SOUND]; std::atomic<uint32_t> head { 0 }, tail { 0 }; std::atomic<bool> held { false }, asked { false }; std::atomic<uint32_t> last { 0 }, from { 0 }, presses { 0 };      // from: where the sound of the newest press begins
    uint32_t used = 0, spent = 0, number = 0;                                // presses: the one on the air, and the last one that is over although the button is still held
    const uint8_t* station = nullptr; char call[12] = "";
};
