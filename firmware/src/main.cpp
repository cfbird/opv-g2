// SPDX-License-Identifier: CERN-OHL-W-2.0
// Station G2 (ESP32-S3, SX1262): pins, clock, USB.  Everything else is in app.h and below, and runs on a computer too (sim/).
#include <Arduino.h>
#include <SPI.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <hal/usb_serial_jtag_ll.h>
#include <soc/gpio_struct.h>
#include "ear.h"
#include "web.h"
namespace {
constexpr int CS = 11, SCLK = 12, MOSI_ = 13, MISO_ = 14, RST = 21, BUSY = 47, DIO1 = 48, BUTTON = 38;      // as in Meshtastic's station_common.h
SPIClass bus(FSPI); portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
struct Board : Port, Link {
    bool locked = false; ear::Ear radio_ear; uint32_t told = 0;
    void begin() {
        digitalWrite(CS, HIGH); pinMode(CS, OUTPUT); digitalWrite(CS, HIGH); pinMode(RST, OUTPUT); digitalWrite(RST, LOW);      // the radio stays in reset until it is needed
        pinMode(BUSY, INPUT); pinMode(DIO1, INPUT); pinMode(BUTTON, INPUT_PULLUP); bus.begin(SCLK, MISO_, MOSI_, -1); bus.beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
    }
    void spi(const uint8_t* out, uint8_t* in, int n) override { bus.transferBytes(out, in, uint32_t(n)); }
    void IRAM_ATTR select(bool on) override { if (on) GPIO.out_w1tc = 1u << CS; else { GPIO.out_w1ts = 1u << CS; if (locked) { locked = false; portEXIT_CRITICAL(&lock); } } }
    bool busy() override { return digitalRead(BUSY); }
    bool dio1() override { return digitalRead(DIO1); }
    void reset(bool on) override { digitalWrite(RST, on ? LOW : HIGH); }
    int64_t now() override { static int64_t fed = 0; int64_t t = esp_timer_get_time(); if (t - fed > 100000) { fed = t; esp_task_wdt_reset(); } return t; }
    void IRAM_ATTR until(int64_t t, bool exact) override {
        for (int64_t d; (d = t - esp_timer_get_time()) > (exact ? 100 : 0);) { if (d > 3000) delay(1); }                       // delay lets USB and the rest of the system work
        if (exact) { portENTER_CRITICAL(&lock); locked = true; while (esp_timer_get_time() < t) {} }                            // until select(false), which starts the transmitter
    }
    bool stop() override { return !digitalRead(BUTTON); }
    int read() override { return Serial.read(); }
    void print(const char* s) override { Serial.print(s); told = millis() | 1; }
    void bytes(const uint8_t* d, uint32_t n) override { const uint32_t t = millis(); while (n && millis() - t < 1000) { const size_t k = Serial.write(d, n < 256 ? n : 256); d += k; n -= uint32_t(k); if (!k) delay(1); } told = millis() | 1; }
    void push() { if (told && millis() - told > 5) { usb_serial_jtag_ll_txfifo_flush(); usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY); if (millis() - told > 200) told = 0; } }      // the end of an answer can get stuck in the USB buffer until the next one: seen on the board, 2 of 60 times.  This wakes the interrupt that sends it
    const uint8_t* signs(uint32_t want, int step, Signs& s) override { return radio_ear.take(MISO_, BUSY, BUTTON, want, step, s); }
} board;
App app(board, board); bool wifi = false;
}
void setup() { board.begin(); Serial.setRxBufferSize(16384); Serial.begin(115200); Serial.setTxTimeoutMs(20); wifi = web::begin(app); esp_task_wdt_init(2, true); esp_task_wdt_add(nullptr); }                    // a program that hangs starts again after 2 seconds, and that puts the radio in reset
void loop() { static bool met = false; if (Serial && !met) { met = true; app.hello(); board.print(wifi ? "Wi-Fi G2-OPV, page https://192.168.4.1\n" : "NO WI-FI\n"); } app.poll(); board.push(); board.now(); delay(1); }
