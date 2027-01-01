// SPDX-License-Identifier: CERN-OHL-W-2.0
// Station G2 (ESP32-S3, SX1262): pins, clock, USB.  Everything else is in app.h and below, and runs on a computer too (sim/).
#include <Arduino.h>
#include <SPI.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/stream_buffer.h>
#include <hal/usb_serial_jtag_ll.h>
#include <soc/gpio_struct.h>
#include "ear.h"
#include "web.h"
#ifdef G2_SELFTEST
#include "selftest.h"
#endif
namespace {
constexpr int CS = 11, SCLK = 12, MOSI_ = 13, MISO_ = 14, RST = 21, BUSY = 47, DIO1 = 48, BUTTON = 38;      // as in Meshtastic's station_common.h
SPIClass bus(FSPI); portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
// USB belongs to one task on core 0.  Core 1 has its interrupts off while it listens; and when both cores write to the USB unit, its interrupt there and print() here, the end of an answer gets lost now and then
namespace usb {
StreamBufferHandle_t out; std::atomic<bool> there { false }, ready { false };
void task(void*) {
    Serial.setRxBufferSize(16384); Serial.begin(115200); Serial.setTxTimeoutMs(20); ready = true; static uint8_t b[256]; uint32_t told = 0;
    for (;;) {
        size_t n = xStreamBufferReceive(out, b, sizeof b, pdMS_TO_TICKS(5)); if (!there && Serial) there = true;
        if (n) { const uint32_t t = millis(); for (size_t k = 0; k < n && millis() - t < 1000;) { const size_t d = Serial.write(b + k, n - k); k += d; if (!d) vTaskDelay(1); } told = millis() | 1; }
        else if (told) { usb_serial_jtag_ll_txfifo_flush(); usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY); if (millis() - told > 200) told = 0; }      // the end of an answer can also get stuck until the next one; this wakes the interrupt that sends it
    }
}
void begin() { out = xStreamBufferCreate(8192, 1); if (!out || xTaskCreatePinnedToCore(task, "usb", 4096, nullptr, 6, nullptr, 0) != pdPASS) ESP.restart(); while (!ready) delay(1); }
void say(const void* d, size_t n) { const uint8_t* p = static_cast<const uint8_t*>(d); const uint32_t t = millis(); while (n && millis() - t < 1000) { const size_t k = xStreamBufferSend(out, p, n, pdMS_TO_TICKS(20)); p += k; n -= k; } }      // one writer at a time: loop(), or while that stands still the listener
}
struct Board : Port, Link {
    bool locked = false; ear::Ear radio_ear;
    void begin() {
        digitalWrite(CS, HIGH); pinMode(CS, OUTPUT); digitalWrite(CS, HIGH); pinMode(RST, OUTPUT); digitalWrite(RST, LOW);      // the radio stays in reset until it is needed
        pinMode(BUSY, INPUT); pinMode(DIO1, INPUT); pinMode(BUTTON, INPUT_PULLUP); bus.begin(SCLK, MISO_, MOSI_, -1); bus.beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
    }
    void spi(const uint8_t* out, uint8_t* in, int n) override { bus.transferBytes(out, in, uint32_t(n)); }
    void IRAM_ATTR select(bool on) override { if (on) GPIO.out_w1tc = 1u << CS; else { GPIO.out_w1ts = 1u << CS; if (locked) { locked = false; portEXIT_CRITICAL(&lock); } } }
    bool busy() override { return digitalRead(BUSY); }
    bool dio1() override { return digitalRead(DIO1); }
    void reset(bool on) override { digitalWrite(RST, on ? LOW : HIGH); }
    int64_t now() override { static int64_t fed = 0; int64_t t = esp_timer_get_time(); if (xPortGetCoreID() == 1 && t - fed > 100000) { fed = t; esp_task_wdt_reset(); } return t; }
    void IRAM_ATTR until(int64_t t, bool exact) override {
        for (int64_t d; (d = t - esp_timer_get_time()) > (exact ? 100 : 0);) { if (d > 3000) delay(1); }                       // delay lets USB and the rest of the system work
        if (exact) { portENTER_CRITICAL(&lock); locked = true; while (esp_timer_get_time() < t) {} }                            // until select(false), which starts the transmitter
    }
    bool stop() override { return !digitalRead(BUTTON); }
    int read() override { return Serial.read(); }
    void print(const char* s) override { usb::say(s, strlen(s)); }
    void bytes(const uint8_t* d, uint32_t n) override { usb::say(d, n); }
    bool live(int step, Listening& to, Signs& s) override { return radio_ear.live(MISO_, BUSY, BUTTON, step, to, s); }
    bool waiting() override { return Serial.available() > 0; }
    uint32_t left() override { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
    uint8_t* room(uint32_t n) override { return radio_ear.space(n); }
    void* fast(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
    uint32_t (*ticks())() override { return [] { return uint32_t(ESP.getCycleCount()); }; }
    const uint8_t* signs(uint32_t want, int step, Signs& s) override { return radio_ear.take(MISO_, BUSY, BUTTON, want, step, s); }
} board;
App app(board, board); bool wifi = false;
}
void setup() { board.begin(); usb::begin(); board.radio_ear.reserve(); app.reserve(); wifi = web::begin(app); esp_task_wdt_init(2, true); esp_task_wdt_add(nullptr); disableCore0WDT(); }                    // a program that hangs starts again after 2 seconds, and that puts the radio in reset.  Only this core, which has the transmitter: on the other one two encrypted greetings in a row can take longer
void loop() { static bool met = false; if (usb::there && !met) { met = true; app.hello(); board.print(wifi ? "Wi-Fi G2-OPV, page https://192.168.4.1\n" : "NO WI-FI\n"); } app.poll(); board.now(); delay(1);
#ifdef G2_SELFTEST
    static int step = 0; if (!step && usb::there) { step = 1; xTaskCreatePinnedToCore(selftest::run, "selftest", 12288, nullptr, 1, nullptr, 0); } if (step == 1 && selftest::ready) { step = 2; board.print(selftest::report); board.print("selftest over\n"); }
#endif
}
