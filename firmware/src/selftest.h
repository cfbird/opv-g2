// SPDX-License-Identifier: CERN-OHL-W-2.0
// The G2 as its own phone, for testing web.h on the board without one (sim/board.py): loads the page over https, then listens through the WebSocket like page.html and writes down what comes and when.
// Only in the build with -DG2_SELFTEST.  It never asks for the transmitter.
#pragma once
#include <WiFiClientSecure.h>
#include "web.h"
namespace selftest {
inline char report[900]; inline std::atomic<bool> ready { false };
inline size_t used = 0;
template <class... A> void note(const char* f, A... a) { const int k = snprintf(report + used, sizeof report - used, f, a...); if (k > 0) used = std::min(sizeof report - 1, used + size_t(k)); }
inline void send(WiFiClientSecure& c, const char* s) { uint8_t b[40]; const size_t n = strlen(s); b[0] = 0x81; b[1] = uint8_t(0x80 | n); memcpy(b + 2, "\x11\x22\x33\x44", 4); for (size_t i = 0; i < n; i++) b[6 + i] = uint8_t(s[i]) ^ b[2 + i % 4]; c.write(b, 6 + n); }
inline bool take(WiFiClientSecure& c, uint8_t* b, size_t n, uint32_t limit) { const uint32_t t = millis(); while (n) { const int k = c.available() ? c.read(b, n) : 0; if (k > 0) { b += k; n -= size_t(k); } else if (millis() - t > limit || !c.connected()) return false; else vTaskDelay(1); } return true; }
inline void run(void*) {
    vTaskDelay(pdMS_TO_TICKS(14000));                                       // time to load the recording
    auto memory = [] { note("  memory: %u free, largest piece %u, least so far %u\n", unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)), unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT))); };
    {
        WiFiClientSecure c; c.setInsecure(); uint32_t t = millis(); const bool good = c.connect("192.168.4.1", 443); const uint32_t shake = millis() - t; c.print("GET / HTTP/1.1\r\nHost: 192.168.4.1\r\n\r\n");
        size_t n = 0, head = 0; uint32_t sum = 0; uint8_t b[256], last[4] = {}; t = millis(); while (millis() - t < 5000) { const int k = c.available() ? c.read(b, sizeof b) : 0; if (k > 0) { for (int i = 0; i < k; i++) { n++; memmove(last, last + 1, 3); last[3] = b[i]; if (head) sum += b[i]; else if (!memcmp(last, "\r\n\r\n", 4)) head = n; } } else if (!c.connected()) break; else vTaskDelay(1); }
        uint32_t want = 0; for (const char* p = web::page_start; p < web::page_end - 1; p++) want += uint8_t(*p);
        note("page: connected %d in %lu ms, %u bytes, %s, closed by the G2 after %lu ms\n", good, (unsigned long)shake, unsigned(n - head), n - head == size_t(web::page_end - web::page_start - 1) && sum == want ? "complete" : "NOT COMPLETE", (unsigned long)(millis() - t)); memory();
    }
    for (int round = 0; round < 2; round++) {
        WiFiClientSecure c; c.setInsecure(); if (!c.connect("192.168.4.1", 443)) { note("NO CONNECTION\n"); break; }
        c.print("GET /ws HTTP/1.1\r\nHost: 192.168.4.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"); uint8_t last[4] = {}; while (memcmp(last, "\r\n\r\n", 4)) { memmove(last, last + 1, 3); if (!take(c, last + 3, 1, 3000)) break; }
        send(c, "?"); send(c, "l1"); uint32_t asked = millis(), began = asked, before = 0, sounds = 0, lost = 0, next = 0, longest = 0, sum = 0xFFFFFFFF, slow = 0, question = 0; int texts = 0; char from[90] = "", over[90] = "", state[150] = ""; const uint32_t length = round ? 3000 : 45000;
        while (millis() - began < length && c.connected()) {
            if (millis() - asked > 400) { asked = question = millis(); send(c, "?"); }
            if (!c.available()) { vTaskDelay(1); continue; }
            uint8_t h[2], b[200]; if (!take(c, h, 2, 1000) || h[1] > 125 || !take(c, b, h[1], 1000)) { note("A BROKEN FRAME %02x %02x\n", h[0], h[1]); break; }
            b[h[1]] = 0; if ((h[0] & 15) == 1) { texts++; const char* s = reinterpret_cast<char*>(b); if (strstr(s, "\"over\":1")) { snprintf(over, sizeof over, "%.80s", s); break; } if (strstr(s, "from")) snprintf(from, sizeof from, "%.80s", s); else { snprintf(state, sizeof state, "%.140s", s); if (question) slow = std::max(slow, uint32_t(millis()) - question); question = 0; } }
            else if ((h[0] & 15) == 2 && h[1] == 84) { const uint32_t k = uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3], now = uint32_t(millis()); if (sounds && k != next) lost += k - next; next = k + 1; if (sounds++) longest = std::max(longest, now - before); before = now; for (int i = 4; i < 84; i++) { sum ^= b[i]; for (int j = 0; j < 8; j++) sum = sum >> 1 ^ (sum & 1 ? 0xEDB88320 : 0); } }
        }
        note("listening %d: %lu sounds, %lu missing, crc %08lx, longest wait %lu ms, slowest answer %lu ms, %d texts\n  %s\n  %s\n  %s\n", round + 1, (unsigned long)sounds, (unsigned long)lost, (unsigned long)~sum, (unsigned long)longest, (unsigned long)slow, texts, from, over, state); memory();
        if (round) c.stop(); else send(c, "l0");
        vTaskDelay(pdMS_TO_TICKS(1000)); note("  the G2 still listens for the phone: %d\n", int(web::app->phone.speaker.on));
    }
    ready = true; vTaskDelete(nullptr);
}
}
