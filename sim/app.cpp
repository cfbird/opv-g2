// SPDX-License-Identifier: CERN-OHL-W-2.0
// The firmware's commands on the simulated chip: takes a script (standard input; "@frames N [bad]" sends N frames as the computer would, "@press" holds the button), prints the answers and what was on the air
#include <iostream>
#include <deque>
#include "../firmware/src/app.h"
#include "chip.h"
struct Wire : Link { std::deque<uint8_t> in; int calls = 0; bool waiting() override { return !in.empty() || ++calls % 50 == 0; } int read() override { if (in.empty()) return -1; int c = in.front(); in.pop_front(); return c; } void print(const char* s) override { fputs(s, stdout); } };
int main() {
    Chip c; Wire w; App a(c, w); a.hello(); std::string l; size_t seen = 0;
    auto shown = [&] { for (; seen < c.air.size(); seen++) { static int m = 0; auto& b = c.air[seen]; if (b.carrier) m++; else { printf("  AIR %zu bits, %.1f ms, %d dBm\n", b.bits.size(), double(b.end - b.start) / 1e6, b.dbm); } if (seen + 1 == c.air.size() && m) { printf("  AIR Morse, %d signs, %d dBm\n", m, b.dbm); m = 0; } } };
    while (std::getline(std::cin, l)) {
        if (l == "@press") { c.stop_at = 0; continue; }
        if (l == "@release") { c.stop_at = INT64_MAX; continue; }
        if (l == "@break") { c.hang_at = c.t; continue; }
        printf("> %s\n", l.c_str()); size_t at = l.find('@'); std::string cmd = l.substr(0, at); for (char x : cmd) w.in.push_back(uint8_t(x)); w.in.push_back('\n');
        if (at != std::string::npos) { int n = 0; char bad[20] = ""; sscanf(l.c_str() + at, "@%d %19s", &n, bad); for (int k = 0; k < n; k++) { uint8_t f[136]; uint8_t id[6]; opv::callsign(!strcmp(bad, "other") ? "W1AW" : "N0CALL", id); opv::test(id, unsigned(k), f); unsigned r = 0xFFFF; for (int i = 0; i < 134; i++) { r ^= unsigned(f[i]) << 8; for (int b = 0; b < 8; b++) r = (r << 1 ^ (r & 0x8000 ? 0x1021 : 0)) & 0xFFFF; } f[134] = uint8_t(r >> 8); f[135] = uint8_t(r); if (!strcmp(bad, "damaged") && k == n - 1) f[50] ^= 1; w.in.push_back(0xA5); for (uint8_t x : f) w.in.push_back(x); } if (strcmp(bad, "silent")) w.in.push_back(4); }
        a.poll(); shown();
    }
    c.finish(); for (auto& f : c.faults) printf("FAULT %s\n", f.c_str());
    return !c.faults.empty();
}
