// SPDX-License-Identifier: CERN-OHL-W-2.0
// From the air to the phone, through the firmware on the simulated chip: when does the G2 listen, what does the phone get, and is anything sent that should not be?
#include "../firmware/src/app.h"
#include "air.h"
#include "chip.h"
struct Wire : Link { std::string in, out; bool over = false; bool waiting() override { return over || !in.empty(); } int read() override { if (in.empty()) return -1; int c = uint8_t(in[0]); in.erase(0, 1); return c; } void print(const char* s) override { out += s; } };
static int bad = 0; static std::vector<std::array<uint8_t, 80>> speech; static std::vector<uint8_t> band;      // band: 1.5 s noise, 75 frames from W1AW/7, 2 s noise
struct Run {
    Chip c; Wire w; App a { c, w }; std::vector<std::pair<double, std::function<void()>>> todo; size_t done = 0; std::vector<std::pair<double, Heard>> got; bool takes = true;
    Run() {
        c.t = 1000000000; c.look = 20000; c.ether = [](int64_t k, int, double) { k %= int64_t(band.size()) * 4; return band[size_t(k / 4)] >> (2 * (k % 4)) & 3; };
        c.each = [this] { Heard h; if (takes) while (a.phone.speaker.get(h)) got.push_back({ now(), h }); while (done < todo.size() && now() >= todo[done].first) todo[done++].second(); };
    }
    double now() { return double(c.t) / 1e9; }
    void at(double s, std::function<void()> f) { todo.push_back({ s, f }); }
    void go(double s) { at(s, [this] { w.over = true; }); while (now() < s) { a.poll(); c.until(c.t / 1000 + 1000, false); } c.each(); c.finish(); }
    void talk(double s, double d) { at(s, [this] { a.phone.press(true, uint32_t(c.t / 1000000)); }); for (int k = 1; k * .04 <= d; k++) at(s + k * .04, [this] { uint8_t x[80] = { 1, 2, 3 }; a.phone.sound(x, 80, uint32_t(c.t / 1000000)); }); at(s + d, [this] { a.phone.press(false, uint32_t(c.t / 1000000)); }); }
    int count(Heard::Kind k) { int n = 0; for (auto& g : got) n += g.second.kind == k; return n; }
    /// A whole transmission: who, every sound in order, the end
    bool whole(size_t i = 0) { if (got.size() < i + 77 || got[i].second.kind != Heard::BEGIN || strcmp(got[i].second.from, "W1AW/7")) return false; for (size_t k = 0; k < 75; k++) { const Heard& h = got[i + 1 + k].second; if (h.kind != Heard::SOUND || h.n != k || memcmp(h.sound, speech[k].data(), 80)) return false; } const Heard& e = got[i + 76].second; return e.kind == Heard::END && e.n == 75 && e.sounds == 75; }
    void show(const char* what, bool ok) { ok &= c.faults.empty(); bad += !ok; std::string o = w.out; for (char& x : o) if (x == '\n') x = '|'; printf("%s %s: %d begun, %d sounds, %d ended, %zu on the air  %s%s\n", ok ? "ok   " : "WRONG", what, count(Heard::BEGIN), count(Heard::SOUND), count(Heard::END), c.air.size(), o.substr(0, 200).c_str(), c.faults.empty() ? "" : ("  FAULT " + c.faults[0]).c_str()); }
};
int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    { uint8_t id[6]; opv::callsign("W1AW/7", id); std::mt19937 g(5); std::vector<int> b; for (uint32_t k = 0; k < 75; k++) { std::array<uint8_t, 80> x; for (auto& v : x) v = uint8_t(g() % 9 ? g() : 0); speech.push_back(x); uint8_t f[134]; opv::voice(id, k, x.data(), f); frame(b, f); } Air a; a.silence(600000); a.msk(b); a.silence(800000); band = a.b; }
    { Run r; r.go(8); r.show("nobody wants to hear: nothing happens", r.got.empty() && r.w.out.empty() && !r.c.air.size()); }
    { Run r; r.at(2, [&r] { r.a.phone.speaker.on = true; }); r.at(8, [&r] { r.a.phone.speaker.on = false; }); r.go(12); bool live = true; for (size_t k = 1; k <= 75 && k < r.got.size(); k++) live &= r.got[k].first > 3.5 + double(k) * .04 && r.got[k].first < 3.65 + double(k) * .04; r.show("the phone listens", r.whole() && live && r.w.out.find("listened for") != std::string::npos && r.got.size() == 77 && !r.c.air.size()); }
    { Run r; r.at(1.5, [&r] { r.a.phone.wish("n0call"); }); r.at(2, [&r] { r.a.phone.speaker.on = true; }); r.talk(4, 2); r.go(34); int morse = 0, voice = 0; double first = 1e9; for (auto& b : r.c.air) { if (b.carrier) morse++; else { voice++; } } for (auto& b : r.c.air) first = std::min(first, double(b.start) / 1e9);
      r.show("pressed while listening: a cut, 2 s on the air, listening again, the callsign, listening again", voice == 50 && morse == 21 && first > 4.1 && first < 4.3 && r.count(Heard::BEGIN) >= 4 && r.count(Heard::BEGIN) == r.count(Heard::END) && r.a.phone.speaker.on && r.got.back().first > 26); }
    { Run r; r.at(2, [&r] { r.a.phone.speaker.on = true; }); r.at(4, [&r] { r.c.stop_at = r.c.t; }); r.at(4.2, [&r] { r.c.stop_at = INT64_MAX; }); r.go(12); r.show("the G2's button ends it, and the phone learns of it", !r.a.phone.speaker.on && r.count(Heard::END) == 1 && r.got.back().first < 4.3); }
    { Run r; r.at(2, [&r] { r.w.in += "listen\n"; }); r.at(3, [&r] { r.a.phone.speaker.on = true; }); r.at(10, [&r] { r.a.phone.speaker.on = false; }); r.at(20, [&r] { r.a.phone.speaker.on = true; }); r.at(21, [&r] { r.w.in += "quiet\n"; }); r.go(24); r.show("computer and phone: the phone's leaving does not end it, quiet does", r.count(Heard::SOUND) >= 75 && r.count(Heard::BEGIN) == r.count(Heard::END) && !r.a.phone.speaker.on && r.w.out.find("listened for") != std::string::npos && r.w.out.find("listened for") == r.w.out.rfind("listened for")); }
    { Run r; r.takes = false; r.at(2, [&r] { r.a.phone.speaker.on = true; }); r.at(20, [&r] { r.takes = true; }); r.go(21); r.show("the phone takes nothing for 18 s: the G2 goes on", r.count(Heard::SOUND) == 31 && r.w.out.find("75 frames") != std::string::npos && r.w.out.find("75 frames") != r.w.out.rfind("75 frames")); }
    { Run r; uint32_t n = uint32_t(band.size()); char x[60]; snprintf(x, sizeof x, "load %u\n", n); r.w.in = x; for (uint32_t k = 0; k < n; k += 4096) { uint32_t m = std::min(4096u, n - k), c = 0xFFFFFFFF; for (uint32_t i = 0; i < m; i++) { c ^= band[k + i]; for (int j = 0; j < 8; j++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); } snprintf(x, sizeof x, "put %u %u %08x\n", k, m, ~c); r.w.in += x; r.w.in.append(reinterpret_cast<const char*>(&band[k]), m); } r.w.in += "replay\n"; r.a.phone.speaker.on = false; double from = r.now();
      r.a.poll(); const bool none = r.got.empty(); r.a.phone.speaker.on = true; r.w.out = ""; r.w.in = "replay\n"; r.got.clear(); from = r.now(); r.at(from + 7.1, [&r] { r.w.over = true; }); r.a.poll(); r.c.each(); r.show("a recording replayed for the phone, as slowly as it was", none && r.whole() && r.got[76].first - from > 5 && r.got[76].first - from < 5.3 && !r.c.air.size()); printf("      %u bytes, %.2f s\n", n, double(n) / 1e5); }
    { Run r; r.at(2, [&r] { r.a.phone.speaker.on = true; r.w.in += "quiet\n"; }); r.go(6); r.show("quiet in the same moment as the phone's wish", !r.a.phone.speaker.on && r.got.empty()); }
    puts(bad ? "WRONG" : "all right"); return bad > 0;
}
