// SPDX-License-Identifier: CERN-OHL-W-2.0
// signs.h on the ESP32-S3: the pulse counter PCNT counts the clock on BUSY, and the processor's own fast inputs (dedicated GPIO, one cycle) look at the pins.
// One core does nothing else meanwhile, with its interrupts off; the other one carries the bytes from the small fast memory to the large slow one, whose pauses would come at the wrong moment.  Everything here runs from RAM.
#pragma once
#include <Arduino.h>
#include <driver/dedic_gpio.h>
#include <driver/pcnt.h>
#include <esp_task_wdt.h>
#include <hal/wdt_hal.h>
#include <soc/gpio_struct.h>
#include <soc/pcnt_struct.h>
#include "signs.h"
namespace ear {
static constexpr uint32_t RING = 32768; static constexpr pcnt_unit_t UNIT = PCNT_UNIT_0;      // the ring lasts for 0.13 s at the fastest rate
struct Job { uint8_t* ring; uint8_t* store; uint32_t bytes; std::atomic<uint32_t> head, tail; std::atomic<bool> over, done, quit; Listening* to; };
struct Pins {
    int shift, button; const std::atomic<bool>& quit;
    static constexpr uint32_t PATIENCE = 500;
    // Three looks, a cycle apart: if the first and the last see the clock high, the middle one does too.  One round takes 11 cycles, give or take one, and the clock 15; so each try comes at another moment of the clock, and the fourth or fifth is a hit.
    // A round of 15 would come back at the same moment for ever.  That is why this is not left to the compiler, whose loop was that long
    SIGNS_INLINE uint32_t high(uint32_t& a, uint32_t& b, uint32_t& c) { uint32_t n = PATIENCE, t; asm volatile("1: ee.get_gpio_in %1\n ee.get_gpio_in %2\n ee.get_gpio_in %3\n and %4, %1, %3\n bany %4, %5, 2f\n nop\n nop\n addi %0, %0, -1\n bnez %0, 1b\n 2:\n" : "+&r"(n), "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(t) : "r"(2u << shift)); return n; }
    SIGNS_INLINE uint32_t low(uint32_t& a, uint32_t& b, uint32_t& c) { uint32_t n = PATIENCE, t; asm volatile("1: ee.get_gpio_in %1\n ee.get_gpio_in %2\n ee.get_gpio_in %3\n or %4, %1, %3\n bnone %4, %5, 2f\n nop\n nop\n addi %0, %0, -1\n bnez %0, 1b\n 2:\n" : "+&r"(n), "=&r"(a), "=&r"(b), "=&r"(c), "=&r"(t) : "r"(2u << shift)); return n; }
    SIGNS_INLINE uint32_t miso() { return 1u << shift; }
    SIGNS_INLINE int count() { return int(PCNT.cnt_unit[UNIT].val & 0xFFFF); }
    SIGNS_INLINE uint32_t cycles() { uint32_t v; asm volatile("rsr.ccount %0" : "=r"(v)); return v; }
    SIGNS_INLINE bool stop() { return !(GPIO.in1.data >> (button - 32) & 1) || quit.load(std::memory_order_relaxed); }                 // a pin above 31
};
static void IRAM_ATTR __attribute__((noinline)) listen(Job& job, uint32_t want, int step, int button, int shift, Signs& s) {
    Pins p { shift, button, job.quit }; portDISABLE_INTERRUPTS(); Signs1<Pins>(p, s).run(job.ring, RING, job.head, job.tail, want, step); portENABLE_INTERRUPTS();
}
class Ear {
public:
    /// Once and for good, before the encrypted connections cut the fast memory into pieces
    bool reserve() { if (!ring) ring = static_cast<uint8_t*>(heap_caps_malloc(RING, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)); return ring; }
    uint8_t* space(uint32_t bytes) {
        if (room < bytes) { heap_caps_free(store); store = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM)); room = store ? bytes : 0; }
        return store;
    }
    /// Called on the core that will listen.  Returns the bytes, valid until the next call, or nullptr
    const uint8_t* take(int miso, int busy, int button, uint32_t want, int step, Signs& s) {
        const uint32_t bytes = want / 4; if (!bytes) { s.fault = "nothing to do"; return nullptr; }
        if (!space(bytes)) { s.fault = "not enough memory"; return nullptr; }
        // above the web server (5), whose encryption can take longer than the ring lasts; below the network itself (18 and more)
        return run(miso, busy, button, bytes, step, carry, 10, nullptr, s) ? store : nullptr;
    }
    /// The same without an end; the other core decodes meanwhile, below the web server, because a decoder that comes a little later does no harm.  After three hours the count of the samples is full, then it returns too
    bool live(int miso, int busy, int button, int step, Listening& to, Signs& s) { return run(miso, busy, button, 0xFFFFFFFC / 4, step, hear, 3, &to, s); }
private:
    bool run(int miso, int busy, int button, uint32_t bytes, int step, void (*other)(void*), int priority, Listening* to, Signs& s) {
        if (!reserve()) { s.fault = "not enough memory"; return false; }
        if (!prepare(miso, busy)) { s.fault = "the ESP32-S3 has no counter or no fast inputs left"; return false; }
        Job job { ring, store, bytes, {}, {}, {}, {}, {}, to };
        if (xTaskCreatePinnedToCore(other, "carry", to ? 8192 : 4096, &job, UBaseType_t(priority), nullptr, 0) != pdPASS) { s.fault = "not enough memory"; return false; }
        pcnt_counter_pause(UNIT); pcnt_counter_clear(UNIT); pcnt_counter_resume(UNIT);
        // Two watchdogs would take the silence for a crash.  The transmitter is off, and look() and since() have a limit of their own
        const bool watched = esp_task_wdt_status(nullptr) == ESP_OK; if (watched) esp_task_wdt_delete(nullptr);
        wdt_hal_context_t w = {}; w.inst = WDT_MWDT1; w.mwdt_dev = &TIMERG1; while (wdt_hal_is_enabled(&w)) { wdt_hal_write_protect_disable(&w); wdt_hal_disable(&w); wdt_hal_write_protect_enable(&w); }      // more than once if the other core has just locked it again
        listen(job, bytes * 4, step, button, shift, s);
        while (!wdt_hal_is_enabled(&w)) { wdt_hal_write_protect_disable(&w); wdt_hal_enable(&w); wdt_hal_feed(&w); wdt_hal_write_protect_enable(&w); }
        if (watched) esp_task_wdt_add(nullptr);
        job.over = true; while (!job.done) { vTaskDelay(1); if (watched) esp_task_wdt_reset(); }
        pcnt_counter_pause(UNIT); return true;
    }
    static void hear(void* a) {
        Job& j = *static_cast<Job*>(a); uint32_t t = 0; static uint8_t b[Listening::BLOCK];
        for (;;) {
            const bool last = j.over;
            while (!j.quit && j.head.load(std::memory_order_acquire) - t >= sizeof b) {
                const uint32_t n = std::min(uint32_t(sizeof b), RING - t % RING); memcpy(b, j.ring + t % RING, n); memcpy(b + n, j.ring, sizeof b - n); t += sizeof b; j.tail.store(t, std::memory_order_release);
                j.to->block(b); if (j.to->enough()) j.quit = true;
            }
            if (last) break;
            vTaskDelay(1);
        }
        j.done = true; vTaskDelete(nullptr);
    }
    static void carry(void* a) {
        Job& j = *static_cast<Job*>(a); uint32_t t = 0;
        for (;;) {
            const bool last = j.over; const uint32_t h = j.head.load(std::memory_order_acquire);
            while (t != h) { const uint32_t n = std::min(std::min(h - t, RING - t % RING), uint32_t(1024)); if (t + n <= j.bytes) memcpy(j.store + t, j.ring + t % RING, n); t += n; j.tail.store(t, std::memory_order_release); }
            if (last) break;
            vTaskDelay(1);
        }
        j.done = true; vTaskDelete(nullptr);
    }
    bool prepare(int miso, int busy) {
        if (ready) return true;
        const int io[2] = { miso, busy }; dedic_gpio_bundle_config_t k = {}; k.gpio_array = io; k.array_size = 2; k.flags.in_en = 1; dedic_gpio_bundle_handle_t b = nullptr; uint32_t mask = 0;
        if (dedic_gpio_new_bundle(&k, &b) != ESP_OK || dedic_gpio_get_in_mask(b, &mask) != ESP_OK || !mask) return false;
        shift = __builtin_ctz(mask); if (mask != 3u << shift) return false;
        pcnt_config_t c = {}; c.pulse_gpio_num = busy; c.ctrl_gpio_num = PCNT_PIN_NOT_USED; c.lctrl_mode = c.hctrl_mode = PCNT_MODE_KEEP; c.pos_mode = PCNT_COUNT_INC; c.neg_mode = PCNT_COUNT_DIS; c.counter_h_lim = Signs1<Pins>::WRAP; c.counter_l_lim = -1; c.unit = UNIT; c.channel = PCNT_CHANNEL_0;
        if (pcnt_unit_config(&c) != ESP_OK || pcnt_filter_disable(UNIT) != ESP_OK || pcnt_event_enable(UNIT, PCNT_EVT_H_LIM) != ESP_OK) return false;      // the filter would swallow 16 MHz; the event (without an interrupt) makes the counter begin anew
        gpio_set_pull_mode(gpio_num_t(busy), GPIO_FLOATING); return ready = true;
    }
    uint8_t *ring = nullptr, *store = nullptr; uint32_t room = 0; bool ready = false; int shift = 0;
};
}
