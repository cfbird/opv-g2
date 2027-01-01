// SPDX-License-Identifier: CERN-OHL-W-2.0
// The few commands of the SX1262 that sending needs.  Hardware (or its simulation) is behind Port.
#pragma once
#include <cstdlib>
#include <vector>
#include <cstdint>
#include <initializer_list>
#include "signs.h"
struct Port {
    virtual void spi(const uint8_t* out, uint8_t* in, int n) = 0;            // in may be null
    virtual void select(bool on) = 0;                                        // chip select; the chip carries a command out when it is released
    virtual bool busy() = 0;
    virtual bool dio1() = 0;
    virtual void reset(bool on) = 0;
    virtual int64_t now() = 0;                                               // microseconds
    virtual void until(int64_t t, bool exact) = 0;                           // exact: nothing may come in between any more, and select(false) must follow at once
    virtual bool stop() = 0;                                                 // the button
    virtual const uint8_t* signs(uint32_t, int, Signs& s) { s.fault = "not possible here"; return nullptr; }     // collects so many samples of so many clocks each (signs.h); the chip must be set up for it.  Valid until the next call
    virtual bool live(int, Listening&, Signs& s) { s.fault = "not possible here"; return false; }      // the same without an end: until enough() says so, or the button is pressed (then true)
    virtual uint8_t* room(uint32_t bytes) { static std::vector<uint8_t> v; v.assign(bytes, 0); return v.data(); }      // where signs() keeps them, for a recording that comes from elsewhere
    virtual void* fast(size_t n) { return malloc(n); }                       // memory in the processor itself
    virtual void unfast(void* m) { free(m); }
    virtual uint32_t left() { return 0; }                                    // how much of it is free
    virtual uint32_t (*ticks())() { return nullptr; }                        // the processor's own clock
    int64_t ended = 0;                                                       // when DIO1 was first seen; whoever waits for long has to look
    bool watch() { if (!ended && dio1()) ended = now(); return ended; }
    virtual ~Port() {}
};
class Radio {
public:
    static constexpr double STEP = 32e6 / (1 << 25);
    static constexpr uint32_t RATE = 18893, SHIFT = 14208;                   // 32 * 32 MHz / 54,200 bit/s;  13,550 Hz / STEP
    static constexpr double BIT = RATE / 1024.0;                             // microseconds
    enum { WHITENING = 0x06B8, LENGTH = 0x06BB, SYNCWORD = 0x06C0, PINS = 0x0587, GAIN = 0x08AC, TXPTR = 0x0802, TXMOD = 0x0889, CLAMP = 0x08D8 };
    enum { DONE = 1, TIMEOUT = 0x200 };
    bool ok = true;                                                          // false once the chip has not answered in time
    explicit Radio(Port& port) : p(port) {}
    void ready() { if (!ok) return; int64_t t = p.now() + 20000; while (p.busy()) if (p.now() > t) { ok = false; return; } }
    void open(const uint8_t* c, int n) { ready(); if (ok) p.select(true); data(c, nullptr, n); }      // the command waits for close()
    void data(const uint8_t* out, uint8_t* in, int n) { if (ok) p.spi(out, in, n); }                 // a chip that has not answered gets nothing more but a reset
    void close() { p.select(false); }
    void cmd(std::initializer_list<uint8_t> c) { open(c.begin(), int(c.size())); close(); }
    void write(int a, const uint8_t* d, int n) { const uint8_t c[3] = { 0x0D, uint8_t(a >> 8), uint8_t(a) }; open(c, 3); data(d, nullptr, n); close(); }
    void write(int a, uint8_t v) { write(a, &v, 1); }
    uint8_t read(int a) { const uint8_t c[4] = { 0x1D, uint8_t(a >> 8), uint8_t(a), 0 }; uint8_t z = 0, v = 0; open(c, 4); data(&z, &v, 1); close(); return v; }
    void buffer(int at, const uint8_t* d, int n) { const uint8_t c[2] = { 0x0E, uint8_t(at) }; open(c, 2); data(d, nullptr, n); close(); }     // goes round after 255
    unsigned answer(uint8_t op) { const uint8_t c[2] = { op, 0 }; const uint8_t z[2] = { 0, 0 }; uint8_t v[2] = { 0, 0 }; open(c, 2); data(z, v, 2); close(); return unsigned(v[0] << 8 | v[1]); }
    unsigned irq() { return answer(0x12); }
    unsigned errors() { return answer(0x17); }
    void clear() { cmd({ 0x02, 0xFF, 0xFF }); }
    void standby() { cmd({ 0x80, 1 }); }                                     // the TCXO stays on
    void off() { standby(); ready(); if (!ok) p.reset(true); }               // a chip that does not answer is held in reset: that switches the transmitter off in any case
    void synthesizer() { cmd({ 0xC1 }); }
    void packet(int preamble, int syncbits, int length) { cmd({ 0x8C, uint8_t(preamble >> 8), uint8_t(preamble), 0, uint8_t(syncbits), 0, 0, uint8_t(length), 1, 0 }); }       // fixed length, no checksum, no whitening
    void frequency(double hz) { uint32_t f = uint32_t(hz / STEP + .5); cmd({ 0x86, uint8_t(f >> 24), uint8_t(f >> 16), uint8_t(f >> 8), uint8_t(f) }); }
    void power(int dbm, uint8_t ramp) { cmd({ 0x8E, uint8_t(int8_t(dbm)), ramp }); }               // ramp: 0 = 10 us, 2 = 40 us, 4 = 200 us
    void modulation(uint32_t shift) { cmd({ 0x8B, uint8_t(RATE >> 16), uint8_t(RATE >> 8), uint8_t(RATE), 0, 0x0B, uint8_t(shift >> 16), uint8_t(shift >> 8), uint8_t(shift) }); }      // no pulse shape: MSK.  shift 0: a carrier
    static void timeout(double us, uint8_t* c) { uint32_t t = uint32_t(us / 15.625 + 1); if (t > 0xFFFFFE) t = 0xFFFFFE; c[0] = 0x83; c[1] = uint8_t(t >> 16); c[2] = uint8_t(t >> 8); c[3] = uint8_t(t); }       // the chip switches off by itself after this, should the program hang
    /// Continuous FSK reception with one of the chip's filters.  The sync word (64 bits) never comes, so the chip goes on listening and finds no packets
    void listen(uint8_t filter) {
        cmd({ 0x8B, uint8_t(RATE >> 16), uint8_t(RATE >> 8), uint8_t(RATE), 0, filter, uint8_t(SHIFT >> 16), uint8_t(SHIFT >> 8), uint8_t(SHIFT) }); packet(32, 64, 255); const uint8_t never[8] = { 0, 0, 0, 1, 0, 0, 0, 1 }; write(SYNCWORD, never, 8);
        write(GAIN, 0x96); clear(); cmd({ 0x82, 0xFF, 0xFF, 0xFF }); p.until(p.now() + 5000, false);
    }
    double level() { double sum = 0; for (int i = 0; i < 20; i++) { sum += answer(0x15) >> 8; p.until(p.now() + 1000, false); } return sum / -40; }      // dBm in the filter
    /// From here on MISO and BUSY carry samples and the chip gives no answers; a reset ends it.  Bits 6 and 7 stay set: without them the chip lets go of the antenna switch and of its own oscillator, as the G2 is wired
    void pins() { write(PINS, 0xE4); p.until(p.now() + 200, false); }
    /// As the Station G2 is wired: TCXO at DIO3 with 1.8 V, antenna switch at DIO2.  Nothing is sent.
    bool begin(double hz, int dbm) {
        ok = hz >= 902e6 && hz <= 928e6 && dbm >= -9 && dbm <= 22; bad = 0; if (!ok) return false;
        p.select(false); p.reset(true); p.until(p.now() + 1000, false); p.reset(false); p.until(p.now() + 5000, false);
        cmd({ 0x80, 0 }); cmd({ 0x96, 1 }); cmd({ 0x97, 2, 0, 1, 0x40 }); cmd({ 0x07, 0, 0 }); cmd({ 0x89, 0x7F }); p.until(p.now() + 10000, false);     // 5 ms for the TCXO, then calibrate everything
        cmd({ 0x98, 0xE1, 0xE9 }); standby(); cmd({ 0x9D, 1 }); cmd({ 0x8A, 0 }); cmd({ 0x93, 0x40 });                    // after a packet the synthesizer stays on
        frequency(hz); cmd({ 0x95, 4, 7, 0, 1 }); power(dbm, 0); modulation(SHIFT);
        write(CLAMP, read(CLAMP) | 0x1E); write(TXMOD, read(TXMOD) | 4); cmd({ 0x8F, 0, 0 });                                              // the first two: data sheet, chapter 15
        cmd({ 0x08, 0x02, 0x01, 0x02, 0x01, 0, 0, 0, 0 }); clear(); bad = errors(); return ok && !(bad & 0x17F);
    }
    unsigned bad = 0;                                                        // what the chip said about its start
    Port& p;
};
