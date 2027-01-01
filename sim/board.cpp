// SPDX-License-Identifier: CERN-OHL-W-2.0
// A whole G2 on the computer: the firmware with the simulated chip, behind something like a serial port.   board SIGNS   prints the port's name and runs until its other end is closed.
// SIGNS: what the chip would hear, one byte per sample (bit 0 I, bit 1 Q), over and over
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include "../firmware/src/app.h"
#include "chip.h"
struct Wire : Link {
    int f; bool waiting() override { pollfd p { f, POLLIN, 0 }; return getppid() == 1 || (poll(&p, 1, 0) == 1 && p.revents & POLLIN); } int read() override { pollfd p { f, POLLIN, 0 }; uint8_t c; if (poll(&p, 1, 0) == 1 && p.revents & POLLIN && ::read(f, &c, 1) == 1) return c; return -1; }
    void bytes(const uint8_t* d, uint32_t n) override { static int k = 0; if (++k % 7 == 3) print("E (1234) a line of the system in between\n"); while (n) { ssize_t r = write(f, d, n); if (r <= 0) return; d += r; n -= uint32_t(r); } }      // on the real board error messages come through the same wire
    void print(const char* s) override { if (write(f, s, strlen(s)) < 0) return; }
};
int main(int n, char** a) {
    if (n < 2) return 2;
    std::ifstream i(a[1], std::ios::binary); std::vector<char> v((std::istreambuf_iterator<char>(i)), {}); if (v.empty()) return 2;
    Wire w; w.f = posix_openpt(O_RDWR | O_NOCTTY); grantpt(w.f); unlockpt(w.f); int keep = open(ptsname(w.f), O_RDWR | O_NOCTTY); termios t; tcgetattr(keep, &t); cfmakeraw(&t); tcsetattr(keep, TCSANOW, &t); printf("%s\n", ptsname(w.f)); fflush(stdout);
    Chip c; c.ether = [&](int64_t k, int, double hz) { static bool told = false; if (!told) { fprintf(stderr, "tuned to %.0f Hz\n", hz); told = true; } return v[size_t(k) % v.size()] & 3; }; App app(c, w);
    while (getppid() != 1) { app.poll(); c.until(c.t / 1000 + 1000, false); usleep(200); for (auto& f : c.faults) fprintf(stderr, "FAULT %s\n", f.c_str()); if (!c.faults.empty()) return 1; }
}
