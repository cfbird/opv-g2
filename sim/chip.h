// SPDX-License-Identifier: CERN-OHL-W-2.0
// An SX1262 for tests on the computer: takes the commands and gives the bits on the air with their times.  It is strict: what the data sheet does not allow is a fault.
// What is not in the data sheet (moving the end of a packet, TX address) is as described for the STM32WL; `extends` says whether this chip goes along.
#pragma once
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "../firmware/src/sx1262.h"
#include "pins.h"
struct Burst { int64_t start; std::vector<uint8_t> bits; int64_t end = 0; bool carrier = false; int dbm = 0; };      // nanoseconds
class Chip : public Port {
public:
    bool extends = false, runaway = false; int resets = 0; int64_t switching = 76000, slip = 0, signend = 0, stop_at = INT64_MAX, hang_at = INT64_MAX; std::vector<Burst> air; std::vector<std::string> faults; int commands = 0;
    double ppm = 0;                                                          // how much faster the computer's clock runs
    int64_t t = 0; bool held = false; std::function<void()> each;              // called whenever time goes on: what other tasks do meanwhile
    Chip() { memset(reg, 0, sizeof reg); memset(buf, 0, sizeof buf); memset(fresh, 0, sizeof fresh); reg[0x6B8] = 1; reg[0x6BB] = 0x0F; }
    void spi(const uint8_t* out, uint8_t* in, int n) override {
        if (!sel) fault("SPI without chip select");
        for (int i = 0; i < n; i++) { go(1000); if (in) in[i] = give(int(c.size())); c.push_back(out[i]); }
    }
    void select(bool on) override { go(200); if (on) { if (busy()) fault("command while busy"); c.clear(); sel = true; } else if (sel) { sel = false; if (!c.empty()) run(); } }
    bool pinned() { return mode == RX && (reg[0x587] & 15) == 4; }
    std::function<int(int64_t, int, double)> ether;                           // what the chip's filter makes of the air: sample number, clocks in a sample, MHz it is tuned to -> signs
    const uint8_t* signs(uint32_t want, int step, Signs& s) override {
        if (!pinned() || (reg[0x587] & 0xC0) != 0xC0) { s.fault = "the chip shows no samples"; return nullptr; }
        const int right = filter == 0x0B ? 64 : filter == 0x12 ? 40 : filter == 0x0A ? 32 : filter == 0x11 ? 20 : filter == 0x09 ? 16 : 0; if (step != right) fault("wrong sample length for the filter");
        static std::vector<uint8_t> ring; ring.assign(32768, 0); store.assign(want / 4, 0); std::atomic<uint32_t> head { 0 }, tail { 0 }; FakePins p; p.step = step; p.phase = 11.3; p.ppm = 15; p.iq = [&](int64_t n) { return ether ? ether(n, step, hz) : int(uint64_t(n + 7) * 0x9E3779B97F4A7C15ull >> 41 & 3); };
        auto carry = [&] { uint32_t t = tail; for (; t != head; t++) if (t < store.size()) store[t] = ring[t % ring.size()]; tail = t; }; p.each = carry; Signs1<FakePins>(p, s).run(ring.data(), uint32_t(ring.size()), head, tail, want, step); carry(); go(int64_t(p.t / .24)); return store.data();
    }
    bool live(int step, Listening& to, Signs& s) override {
        if (!pinned() || (reg[0x587] & 0xC0) != 0xC0) { s.fault = "the chip shows no samples"; return false; }
        if (filter != 0x12 || step != 40) fault("wrong sample length for the filter");
        std::vector<uint8_t> ring(32768), b(Listening::BLOCK); std::atomic<uint32_t> head { 0 }, tail { 0 }; FakePins p; p.step = step; p.phase = 11.3; p.ppm = 15; bool quit = false; double was = 0; p.iq = [&](int64_t n) { return ether ? ether(n + heard, step, hz) : int(uint64_t(n + 7) * 0x9E3779B97F4A7C15ull >> 41 & 3); };
        p.each = [&] { while (!quit && head - tail >= b.size()) { for (size_t i = 0; i < b.size(); i++) b[i] = ring[(tail + i) % ring.size()]; tail = uint32_t(tail + b.size()); go(int64_t((p.t - was) / .24)); was = p.t; to.block(b.data()); quit = to.enough() || t > stop_at; } }; p.button = [&] { return quit; };
        Signs1<FakePins>(p, s).run(ring.data(), uint32_t(ring.size()), head, tail, 0xFFFFFFFC, step); heard += int64_t(s.samples); return true;
    }
    int64_t heard = 0;
    std::vector<uint8_t> store;
    bool busy() override { go(100); if (pinned()) { fault("BUSY asked while it carries the clock"); return false; } return t < free || t > hang_at; }
    int64_t look = 100;                                                     // how long a look at DIO1 takes; more makes long tests faster
    bool dio1() override { go(look); return irq & mask; }
    void reset(bool on) override { resets += on; if (on) { if (mode == TX || mode == CW) end(t); mode = RC; free = t + 1000000; held = true; reg[0x587] = 0xC0; } else held = false; }
    int64_t now() override { go(100); return int64_t(double(t) / 1000 * (1 + ppm * 1e-6)); }
    void until(int64_t us, bool exact) override { int64_t n = int64_t(double(us) * 1000 / (1 + ppm * 1e-6)) + 1 + (exact ? 0 : slip); if (n > t) go(n - t); }
    bool stop() override { return t > stop_at; }
    void fault(const std::string& s) { if (faults.size() < 20) faults.push_back(s + " at " + std::to_string(t / 1000) + " us"); }
    void finish() { go(1000000); if (mode == TX || mode == CW) { fault("left sending"); } }
private:
    enum { RC, XOSC, FS, TX, CW, RX }; int mode = RC; int filter = 0; int64_t free = 0; bool sel = false; std::vector<uint8_t> c; uint8_t reg[4096], buf[256]; bool fresh[256]; unsigned irq = 0, mask = 0, dio1mask = 0; double hz = 0, rate = 0, shift = 0;
    int preamble = 0, sync = 0, length = 0, fallback = 0x20, dbm = 0, base = 0; bool tcxo = false, antenna = false, calibrated = false; int64_t next = 0, limit = 0, ramped = 0; double byte_ns = 0, clock = 0; long sent = 0; int latched = 0;
    void go(int64_t ns) { int64_t e = t + ns; while (mode == TX && int64_t(clock + byte_ns * 1.) <= e && step()) {} if (mode == TX && air.back().carrier && e >= signend) { irq |= 1; end(signend); }
        if ((mode == TX || mode == CW) && limit && e >= limit) { irq |= 0x200; end(limit); } t = e; if (each) each(); }
    void end(int64_t at) { air.back().end = at; mode = fallback == 0x40 ? FS : fallback == 0x30 ? XOSC : RC; next = at; }
    // one more byte of payload is over; false at the end of the packet
    bool step() {
        t = int64_t(clock + byte_ns); clock += byte_ns; sent++; if (over()) { irq |= 1; end(t); return false; }
        put(); return true;
    }
    bool over() { bool inf = reg[0x6B8] & 2; if (runaway && inf) return false; if (extends && inf) { if (reg[0x802] == reg[0x6BB]) { reg[0x802]++; return true; } return false; } return sent >= latched; }
    void put() { uint8_t& p = reg[0x802]; if (!fresh[p] && !runaway) fault("byte " + std::to_string(p) + " sent that was not written"); fresh[p] = false; bits(buf[p], 8); p++; }
    void bits(unsigned v, int n) { for (int i = n - 1; i >= 0; i--) air.back().bits.push_back(v >> i & 1); }
    unsigned give(int k) {                                                    // answer number k of a command
        int op = c.empty() ? 0 : c[0]; if (op == 0x1D) return k >= 4 ? reg[((c[1] << 8 | c[2]) + k - 4) & 4095] : 0;
        if (op == 0x15) return k == 2 ? 180 : 0;                              // -90 dBm
        if (op == 0x17) return k == 3 && !calibrated ? 0x20 : 0;
        if (op == 0x12) return k == 2 ? irq >> 8 : k == 3 ? irq & 255 : 0;
        return 0;
    }
    void need(size_t n) { if (c.size() != n) fault("command " + std::to_string(c[0]) + " with " + std::to_string(c.size()) + " bytes"); }
    void run() {
        int op = c[0]; commands++; free = t + 1500; bool on = mode == TX || mode == CW;
        if (on && op != 0x0D && op != 0x1D && op != 0x0E && op != 0x12 && op != 0x80 && op != 0x02) fault("command " + std::to_string(op) + " while sending");
        switch (op) {
        case 0x80: need(2); if (on) { if (mode == TX && !runaway && !air.back().carrier) fault("packet broken off"); end(t); } mode = c[1] ? XOSC : RC; if (c[1] && !tcxo) fault("no TCXO"); break;
        case 0xC1: need(1); mode = FS; free = t + 60000; break;
        case 0x97: need(5); tcxo = c[1] == 2; if (mode != RC) fault("TCXO not in RC standby"); break;
        case 0x89: need(2); calibrated = tcxo; free = t + 3500000; break;
        case 0x9D: need(2); antenna = c[1]; break;
        case 0x86: need(5); hz = double(uint32_t(c[1]) << 24 | uint32_t(c[2]) << 16 | uint32_t(c[3]) << 8 | c[4]) * Radio::STEP; break;
        case 0x8E: need(3); dbm = int8_t(c[1]); ramped = c[2] == 0 ? 10000 : c[2] == 2 ? 40000 : 200000; break;
        case 0x8B: need(9); filter = c[5]; rate = 32 * 32e6 / (c[1] << 16 | c[2] << 8 | c[3]); shift = (c[6] << 16 | c[7] << 8 | c[8]) * Radio::STEP; if (c[4]) fault("pulse shape"); break;
        case 0x8C: need(10); preamble = c[1] << 8 | c[2]; sync = c[4]; length = c[7]; reg[0x6BB] = uint8_t(length); if (preamble < 8) fault("preamble too short"); if (c[8] != 1 || c[9]) fault("checksum or whitening"); break;
        case 0x08: need(9); mask = unsigned(c[3] << 8 | c[4]) & unsigned(c[1] << 8 | c[2]); break;
        case 0x02: need(3); irq = 0; break;
        case 0x8F: need(3); base = c[1]; break;
        case 0x93: need(2); fallback = c[1]; break;
        case 0x12: case 0x17: need(4); break;
        case 0x07: need(3); break; case 0x15: need(4); if (mode != RX) fault("level without reception"); break;
        case 0x82: need(4); if (!antenna) fault("antenna switch not set"); mode = RX; free = t + 100000; break;
        case 0x96: need(2); if (mode != RC) fault("regulator not in RC standby"); break; case 0x95: need(5); break; case 0x98: need(3); if (mode != RC) fault("image calibration not in RC standby"); break; case 0x8A: need(2); break;
        case 0x0D: for (size_t i = 3; i < c.size(); i++) reg[((c[1] << 8 | c[2]) + int(i) - 3) & 4095] = c[i]; break;
        case 0x1D: break;
        case 0x0E: for (size_t i = 2; i < c.size(); i++) { uint8_t a = uint8_t(c[1] + i - 2); if (fresh[a] && !runaway && !air.empty() && mode == TX) fault("byte " + std::to_string(a) + " written over before it was sent"); buf[a] = c[i]; fresh[a] = true; } break;
        case 0xD1: need(1); begin(); mode = CW; air.back().carrier = true; limit = 0; break;
        case 0x83: { need(4); begin(); mode = TX; int64_t l = c[1] << 16 | c[2] << 8 | c[3]; limit = l ? t + l * 15625 : 0; if (shift == 0) { air.back().carrier = true; clock = 1e18; byte_ns = 0; signend = air.back().start + int64_t((preamble + sync + 8 * length) * 1e9 / rate); break; } latched = length; sent = 0; reg[0x802] = uint8_t(base); for (int i = 0; i < preamble; i++) air.back().bits.push_back(i % 2);
            for (int i = 0; i < sync; i++) { air.back().bits.push_back(reg[0x6C0 + i / 8] >> (7 - i % 8) & 1); }
            byte_ns = 8e9 / rate; clock = double(air.back().start) + (preamble + sync) * 1e9 / rate; put(); break; }
        default: fault("unknown command " + std::to_string(op));
        }
    }
    void begin() { if (!antenna) fault("antenna switch not set"); if (hz < 902e6 || hz > 928e6) fault("frequency"); if (dbm > 19) fault("power"); Burst b; b.start = t + (mode == FS ? switching : 105000) + ramped; b.dbm = dbm; air.push_back(b); free = t + 100000; }
};
