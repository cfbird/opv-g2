// SPDX-License-Identifier: CERN-OHL-W-2.0
// Runs the firmware's sender on the simulated chip.   run packets|endless|morse FRAMES [extends=1] [stop=SECONDS] [hang=SECONDS] [slow=MICROSECONDS per frame]    Writes what was on the air: start in ns, end, carrier or bits
#include <cstdlib>
#include "../firmware/src/sender.h"
#include "chip.h"
struct Test : Source { uint8_t id[6]; int left, n = 0; Chip& c; int64_t slow; int block = -1; Test(Chip& chip, int frames, int64_t us) : left(frames), c(chip), slow(us) { opv::callsign("N0CALL", id); } bool next(uint8_t* f) override { if (!left) { if (n == block) for (int64_t e = c.now() + 500000; c.now() < e;) { c.watch(); c.until(c.now() + 500, false); } return false; } left--; for (int64_t e = c.now() + slow + (n == block ? 500000 : 0); c.now() < e;) { c.watch(); c.until(c.now() + 500, false); } opv::test(id, uint32_t(n++), f); return true; } };
int main(int n, char** a) {
    if (n < 3) return 2;
    Chip c; int64_t slow = 0; int block = -1; for (int i = 3; i < n; i++) { double v = atof(strchr(a[i], '=') + 1); if (!strncmp(a[i], "extends", 7)) c.extends = v; if (!strncmp(a[i], "ppm", 3)) c.ppm = v; if (!strncmp(a[i], "runaway", 7)) c.runaway = v; if (!strncmp(a[i], "block", 5)) block = int(v); if (!strncmp(a[i], "stop", 4)) c.stop_at = int64_t(v * 1e9); if (!strncmp(a[i], "hang", 4)) c.hang_at = int64_t(v * 1e9); if (!strncmp(a[i], "slow", 4)) slow = int64_t(v); }
    Radio r(c); if (!r.begin(925.1e6, -9)) { fprintf(stderr, "chip not ready: %x\n", r.bad); return 1; }
    Test s(c, atoi(a[2]), slow); s.block = block; Report o; std::string m = a[1];
    if (m == "packets") o = sender::packets(r, s); else if (m == "endless") o = sender::endless(r, s); else sender::morse(r, "N0CALL", -9);
    c.finish(); fprintf(stderr, "%s: %d frames, late %d, cut %d, stopped %d, chip %d, only255 %d, least %d; %zu bursts, %d commands, %zu faults\n", a[1], o.frames, o.late, o.cut, o.stopped, o.chip, o.only255, o.least, c.air.size(), c.commands, c.faults.size());
    for (auto& f : c.faults) fprintf(stderr, "FAULT %s\n", f.c_str());
    for (auto& b : c.air) { printf("%lld %lld ", (long long)b.start, (long long)b.end); if (b.carrier) printf("carrier"); for (uint8_t x : b.bits) putchar('0' + x); printf("\n"); }
    return !c.faults.empty();
}
