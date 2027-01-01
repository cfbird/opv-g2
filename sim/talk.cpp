// SPDX-License-Identifier: CERN-OHL-W-2.0
// The phone's way through the firmware on the simulated chip: when is something on the air, what, and when does it stop
#include <deque>
#include "../firmware/src/app.h"
#include "chip.h"
struct Wire : Link { std::string in, out; int read() override { if (in.empty()) return -1; int c = uint8_t(in[0]); in.erase(0, 1); return c; } void print(const char* s) override { out += s; } };
int bad = 0;
struct Run {
    Chip c; Wire w; App a{c, w}; std::deque<std::pair<double, std::function<void()>>> todo; std::vector<std::array<uint8_t, 80>> said;
    uint32_t ms() { return uint32_t(c.t / 1000000); }
    explicit Run(bool call = true) { c.t = 1000000000; c.look = 20000; c.each = [this] { while (!todo.empty() && double(c.t) / 1e9 >= todo[0].first) { auto f = todo[0].second; todo.pop_front(); f(); } }; if (call) at(1.1, [this] { a.phone.wish("n0call"); }); }
    void at(double s, std::function<void()> f) { size_t i = todo.size(); while (i && todo[i - 1].first > s) i--; todo.insert(todo.begin() + long(i), { s, f }); }
    /// pressed at s, for d seconds; jitter: some frames come so many ms late (all behind them wait too, as with TCP); stall: nothing comes for so long in the middle; gone: neither sound nor release after that time
    void over(double s, double d, double jitter = 0, double stall = 0, double gone = 1e9, double ppm = 0, int size = 80) {
        at(s, [this] { a.phone.press(true, ms()); }); double before = 0;
        for (int k = 1; k * .04 <= d; k++) { double u = s + k * .04 * (1 + ppm * 1e-6) + (rand() % 100 < 20 ? jitter / 1000 : 0); if (stall > 0 && k * .04 > d / 2 && k * .04 < d / 2 + stall) u = s + d / 2 + stall; if (u < before) u = before; before = u;
            if (u - s < gone) { std::array<uint8_t, 80> x; for (auto& v : x) v = uint8_t(rand() % 9 ? rand() : 0); at(u, [this, x, size] { if (a.phone.sound(x.data(), size, ms())) said.push_back(x); }); } }
        if (gone > d) at(std::max(s + d, before), [this] { a.phone.press(false, ms()); });
    }
    void go(double s) { while (c.t < int64_t(s * 1e9)) { a.poll(); c.until(c.t / 1000 + 1000, false); } c.finish(); }
    struct Tx { double from, to; int n; bool morse; };
    std::vector<Tx> tx() { std::vector<Tx> v; for (auto& b : c.air) { double f = double(b.start) / 1e9, e = double(b.end) / 1e9; if (!v.empty() && v.back().morse == b.carrier && f - v.back().to < 1) { v.back().to = e; v.back().n++; } else v.push_back({ f, e, 1, b.carrier }); } return v; }
    /// voice frames on the air: which of `said` each one is; -1 without sound; -2 neither
    std::vector<int> frames() { std::vector<int> v; uint8_t id[6], f[134], a271[271]; opv::callsign("N0CALL", id); static const uint8_t none[134] = {}; size_t next = 0; uint32_t n = 0;
        for (auto& b : c.air) if (!b.carrier) { std::string s; int found = -2; for (size_t k = next; k < next + 40 && found == -2; k++) for (uint32_t m = n; m < n + 40 && found == -2; m++) { if (k >= said.size()) break; opv::voice(id, m, said[k].data(), f); opv::encode(f, a271); bool same = true; for (int i = 0; i < 2104 && same; i++) same = b.bits[size_t(24 + i)] == (a271[i / 8] >> (7 - i % 8) & 1); if (same) { found = int(k); next = k + 1; n = m + 1; } if (m > n + 3 && k == next) {} }
            if (found == -2) { opv::test(id, 0, f); memcpy(f + 12, none, 122); opv::encode(f, a271); bool same = true; for (int i = 0; i < 2104 && same; i++) same = b.bits[size_t(24 + i)] == (a271[i / 8] >> (7 - i % 8) & 1); if (same) found = -1; }
            v.push_back(found); } return v; }
    void show(const char* what, bool ok) { bad += !ok; printf("%s %s:", ok ? "ok   " : "WRONG", what); for (auto& x : tx()) printf(" [%.2f-%.2f s %s %d]", x.from, x.to, x.morse ? "Morse" : "voice", x.n); std::string o = w.out; for (char& x : o) if (x == '\n') x = '|'; printf("  %s%s\n", o.substr(0, 170).c_str(), c.faults.empty() ? "" : ("  FAULT " + c.faults[0]).c_str()); }
};
int count(const std::vector<int>& v, int x) { int n = 0; for (int y : v) n += y == x; return n; }
int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    { Run r; r.over(2, 5); r.go(40); auto t = r.tx(); auto f = r.frames(); bool order = true; for (size_t i = 0; i < f.size(); i++) order &= f[i] == int(i); r.show("5 s of speech, the callsign 15 s later", t.size() == 2 && f.size() == 125 && order && t[1].morse && t[1].from - t[0].to > 14.9 && t[1].from - t[0].to < 15.3 && t[0].from < 2.25 && r.c.faults.empty()); }
    { Run r; r.over(2, 20, 90); r.go(50); auto f = r.frames(); r.show("every fifth frame 90 ms late", r.tx().size() == 2 && count(f, -1) == 0 && count(f, -2) == 0 && f.size() == 500 && r.c.faults.empty()); }
    { Run r; r.over(2, 10, 0, .35); r.go(40); auto f = r.frames(); r.show("nothing for 0.35 s, then all at once", r.tx().size() == 2 && count(f, -1) > 2 && count(f, -1) < 9 && count(f, -2) == 0 && f.back() == 249 && r.c.faults.empty()); }
    { Run r; r.over(2, 10, 0, 0, 4); r.go(60); auto t = r.tx(); r.show("the phone vanishes after 4 s while the button is held", t.size() == 2 && t[0].to < 6.5 && t[1].from < 22 && r.c.faults.empty()); r.over(61, 3); r.at(60, [&r] { r.a.phone.press(false, r.ms()); }); r.go(90); r.show("  and it comes back", r.tx().size() == 4); }
    { Run r(false); r.over(2, 5); r.go(30); r.show("no callsign", r.c.air.empty() && r.a.phone.state == Phone::NO_CALL); }
    { Run r; r.over(2, 200); r.go(230); auto t = r.tx(); r.show("held for 200 s", t.size() == 2 && t[0].n == 3000 && r.c.faults.empty()); r.over(231, 2); r.go(260); r.show("  and pressed again", r.tx().size() == 4); }
    { Run r; r.over(2, 3); r.over(8, 3); r.over(20, 3); r.go(60); auto t = r.tx(); r.show("three overs, one callsign", t.size() == 4 && t[3].morse && r.c.faults.empty()); }
    { Run r; for (int k = 0; k < 70; k++) r.over(2 + 12 * k, 6); r.go(880); auto t = r.tx(); double last = t[0].from, worst = 0; int m = 0; for (auto& x : t) if (x.morse) { worst = std::max(worst, x.to - last); last = x.to; m++; } r.w.out = ""; bool ok = m == 2 && worst < 600 && r.c.faults.empty(); r.c.air.clear(); r.show(("14 minutes of short overs: " + std::to_string(m) + " callsigns, at most " + std::to_string(int(worst)) + " s apart").c_str(), ok); }
    for (double ppm : { 300., -300. }) { Run r; r.over(2, 110, 0, 0, 1e9, ppm); r.go(140); auto f = r.frames(); r.show(ppm > 0 ? "the phone's clock 300 ppm slow" : "the phone's clock 300 ppm fast", r.tx().size() == 2 && count(f, -2) == 0 && count(f, -1) <= 2 && f.size() >= 2748 && r.c.faults.empty()); }
    { Run r; r.over(2, 5, 0, 0, 1e9, 0, 79); r.go(30); r.show("not 80 bytes", r.c.air.empty()); }
    { Run r; r.over(2, .1); r.over(4, .5); r.go(30); auto t = r.tx(); r.show("0.1 s: nothing; 0.5 s: 12 frames", t.size() == 2 && t[0].n == 12 && t[0].from > 4); }
    { Run r; r.over(2, 10); r.at(5, [&r] { r.c.stop_at = r.c.t; }); r.at(8, [&r] { r.c.stop_at = INT64_MAX; }); r.go(40); auto t = r.tx(); r.show("the G2's button at 5 s stops it until the phone lets go", t.size() == 2 && t[0].to < 5.1 && t[1].morse && r.c.faults.empty()); r.over(41, 2); r.go(70); r.show("  and pressed again", r.tx().size() == 4); }
    { Run r; r.over(2, 5); r.over(23, 8); r.go(70); auto t = r.tx(); r.show("pressed during the callsign", t.size() == 4 && t[1].morse && !t[2].morse && t[2].from > t[1].to && r.c.faults.empty()); }
    { Run r; r.over(2, .13); r.over(2.2, .13); r.over(2.4, 2); r.go(30); auto t = r.tx(); auto f = r.frames(); r.show("two taps and an over: nothing of the taps goes out", t.size() == 2 && f.size() == 50 && !f.empty() && f[0] == 6 && r.c.faults.empty()); }
    { bool ok = true; size_t n = 0; for (int k = 0; k < 40; k++) { Run r; r.over(2, 2); r.over(4.002 + k * .004, 2); r.go(30); auto t = r.tx(); int v = 0; for (auto& x : t) if (!x.morse) v += x.n; ok &= v >= 96 && t.back().morse && r.c.faults.empty(); n += size_t(v); } Run r; r.show(("let go and pressed again after 2 to 160 ms, 40 times: never locked out, " + std::to_string(n) + " frames of 4000").c_str(), ok); }
    { double worst = 0; int m = 0; bool ok = true; for (double off : { -2., 0., 13., 14.8 }) { Run r; r.over(2, 1); for (double u = 14; u < 435 + off; u += 13) r.over(u, 1); r.over(441.5 + off, 120); r.go(640); auto t = r.tx(); double first = t[0].from; for (auto& x : t) { if (x.morse) { worst = std::max(worst, x.to - first); m++; first = 1e9; } else if (first > 1e8) first = x.from; } ok &= r.c.faults.empty(); } Run r; r.show(("a long over at the worst moment: callsign after at most " + std::to_string(int(worst)) + " s").c_str(), ok && m >= 4 && worst < 600); }
    { Run r; r.over(2, 3); r.at(8, [&r] { r.a.phone.wish("w1aw"); }); r.over(20, 2); r.go(50); auto t = r.tx(); r.show("another callsign: the old one is sent first", t.size() == 4 && t[1].morse && t[1].from < 8.3 && t[1].n == 21 && t[3].morse && t[3].n == 13 && r.c.faults.empty()); }
    { Run r; r.over(2, 3); r.at(8, [&r] { r.w.in += "freq 915.5\n"; }); r.go(40); auto t = r.tx(); r.show("another frequency: the callsign first, on the old one", t.size() == 2 && t[1].morse && t[1].from < 8.3 && r.w.out.find("callsign sent") < r.w.out.find("915.5") && r.c.faults.empty()); }
    { Run r; r.over(2, 3); r.at(19, [&r] { r.w.in += "id\n"; }); r.go(50); auto t = r.tx(); r.show("the callsign asked for just before it was due: it goes out once", t.size() == 2 && t[1].morse && t[1].n == 21 && r.c.faults.empty()); }
    { Run r; r.at(1.5, [&r] { r.c.hang_at = r.c.t; }); r.over(2, 5); r.go(9); r.show(("the chip does not answer from the start: " + std::to_string(r.c.resets) + " restarts in 5 s with the button held").c_str(), r.c.air.empty() && r.a.phone.state == Phone::CHIP && r.c.resets < 6); }
    { Run r; r.over(2, 5); r.at(3, [&r] { r.c.hang_at = r.c.t; }); r.go(30); r.show("the chip hangs", r.c.held && r.a.phone.state == Phone::CHIP); }
    puts(bad ? "WRONG" : "all right"); return bad > 0;
}
