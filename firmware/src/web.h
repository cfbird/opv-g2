// SPDX-License-Identifier: CERN-OHL-W-2.0
// The G2's own Wi-Fi network with one page for a phone (page.html).  https, because browsers give the microphone to nobody else; the certificate is our own, so the browser warns once.
// Runs on the other core than the radio.  Whoever knows the network's password can talk and listen; power and frequency can only be changed over USB.
#pragma once
#include <WiFi.h>
#include <esp_https_server.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <unistd.h>
#include "app.h"
namespace web {
extern "C" {
extern const char page_start[] asm("_binary_src_page_html_start"), page_end[] asm("_binary_src_page_html_end"), word_start[] asm("_binary_secret_wifi_txt_start");
extern const uint8_t cert_start[] asm("_binary_secret_cert_pem_start"), cert_end[] asm("_binary_secret_cert_pem_end"), key_start[] asm("_binary_secret_key_pem_start"), key_end[] asm("_binary_secret_key_pem_end");
}
inline App* app; inline int talker = -1; inline uint32_t heard = 0;           // the connection that has the button, and when it was last heard; only this task uses them
inline uint32_t ms() { return uint32_t(esp_timer_get_time() / 1000); }
inline void let_go() { if (talker >= 0) app->phone.press(false, ms()); talker = -1; }
// To the phone that listens: 4 bytes number and 80 bytes sound, and who it is as text.  Only this task writes to the connections; the receiver's task puts things into the ring and rings
inline httpd_handle_t server; inline int listener = -1; inline std::atomic<bool> rung { false };
inline void deaf() { listener = -1; app->phone.speaker.on = false; }
/// cur: the connection whose handler calls this.  False: it is dead, and the handler has to say so; closing it from here would be carried out later, when its place may belong to a new one
inline bool deliver(int cur) {
    rung = false; Heard h; bool good = true;
    for (uint32_t k = 0; k < Speaker::ROOM && app->phone.speaker.get(h); k++) {      // not for ever: a slow phone must still be able to say that it wants to stop
        if (listener < 0) continue;
        uint8_t b[112]; httpd_ws_frame_t f = {}; f.final = true; f.payload = b;
        if (h.kind == Heard::SOUND) { f.type = HTTPD_WS_TYPE_BINARY; for (int i = 0; i < 4; i++) b[i] = uint8_t(h.n >> (24 - 8 * i)); memcpy(b + 4, h.sound, opv::SOUND); f.len = 4 + opv::SOUND; }
        else { f.type = HTTPD_WS_TYPE_TEXT; f.len = size_t(snprintf(reinterpret_cast<char*>(b), sizeof b, "{\"from\":\"%s\",\"over\":%d,\"frames\":%lu,\"sounds\":%lu}", h.from, h.kind == Heard::END, (unsigned long)h.n, (unsigned long)h.sounds)); }
        if (httpd_ws_send_frame_async(server, listener, &f) != ESP_OK) { if (listener == cur) good = false; else httpd_sess_trigger_close(server, listener); deaf(); }
    }
    return good;
}
inline void bell() { if (!rung.exchange(true) && httpd_queue_work(server, [](void*) { deliver(-1); }, nullptr) != ESP_OK) rung = false; }      // should the message get lost, the phone's next question (every 0.4 s) does it
inline esp_err_t page(httpd_req_t* q) {
    httpd_resp_set_type(q, "text/html; charset=utf-8"); httpd_resp_set_hdr(q, "Cache-Control", "no-store"); httpd_resp_set_hdr(q, "Connection", "close");
    httpd_resp_send(q, page_start, page_end - page_start - 1); return ESP_FAIL;      // closes the connection at once: each encrypted one takes more than 40 kB of the fast memory, and the receiver needs 120
}
inline esp_err_t talk(httpd_req_t* q) {
    if (q->method == HTTP_GET) return ESP_OK;                                // the greeting
    uint8_t b[96] = {}; httpd_ws_frame_t f = {}; f.payload = b; esp_err_t e = httpd_ws_recv_frame(q, &f, sizeof b - 1); if (e != ESP_OK) return e;
    Phone& h = app->phone; const int fd = httpd_req_to_sockfd(q);
    if (fd == talker) heard = ms(); else if (talker >= 0 && ms() - heard > 2000) let_go();                   // a phone that has left the network without a word does not keep the button (the page speaks at least every 0.4 s)
    if (f.type == HTTPD_WS_TYPE_BINARY) { if (fd == talker) h.sound(b, int(f.len), ms()); return ESP_OK; }
    if (f.type != HTTPD_WS_TYPE_TEXT) return ESP_OK;
    if (b[0] == '1' && talker < 0) { talker = fd; heard = ms(); h.press(true, heard); }
    else if (b[0] == '0' && talker == fd) let_go();
    else if (b[0] == 'l' && b[1] == '1') {
        auto set = [fd](int level, int what, int v) { setsockopt(fd, level, what, &v, sizeof v); };
        set(IPPROTO_TCP, TCP_NODELAY, 1); set(SOL_SOCKET, SO_KEEPALIVE, 1); set(IPPROTO_TCP, TCP_KEEPIDLE, 5); set(IPPROTO_TCP, TCP_KEEPINTVL, 2); set(IPPROTO_TCP, TCP_KEEPCNT, 3);      // a phone that has left the network without a word is noticed after 11 s
        Heard old; if (!h.speaker.on || listener != fd) while (h.speaker.get(old)) {}
        listener = fd; h.speaker.on = true;
    }
    else if (b[0] == 'l' && fd == listener) deaf();
    else if (b[0] == 'c' && b[1] == ' ' && talker < 0) h.wish(reinterpret_cast<const char*>(b) + 2);
    if (listener >= 0 && !deliver(fd)) return ESP_FAIL;
    char s[160]; httpd_ws_frame_t a = {}; a.type = HTTPD_WS_TYPE_TEXT; a.final = true; a.payload = reinterpret_cast<uint8_t*>(s);
    a.len = size_t(snprintf(s, sizeof s, "{\"state\":%d,\"sent\":%d,\"gaps\":%d,\"hz\":%lu,\"dbm\":%d,\"ear\":%d}", int(h.state), int(h.sent), int(h.gaps), (unsigned long)app->frequency(), app->power(), fd == listener && h.speaker.on)); return httpd_ws_send_frame(q, &a);
}
inline void gone(httpd_handle_t, int fd) { if (fd == talker) let_go(); if (fd == listener) deaf(); close(fd); }
inline bool begin(App& a) {
    app = &a; WiFi.persistent(false);                                        // nothing is written to the flash: that would stop both cores
    char w[64] = {}; for (int i = 0; i < 63 && word_start[i] > ' '; i++) w[i] = word_start[i];
    if (strlen(w) < 12 || !WiFi.mode(WIFI_AP) || !WiFi.softAP("G2-OPV", w, 6, 0, 1)) return false;                  // one phone: the encrypted greeting of a second one would hold up the sound of the first
    WiFi.setTxPower(WIFI_POWER_11dBm); esp_wifi_set_inactive_time(WIFI_IF_AP, 30);                          // a phone that is gone makes room after 30 s
    httpd_ssl_config_t c = HTTPD_SSL_CONFIG_DEFAULT(); c.httpd.core_id = 0; c.httpd.stack_size = 16384; c.httpd.max_open_sockets = 2;                 // for more there is no memory; the one not used for longest makes room
    c.httpd.recv_wait_timeout = c.httpd.send_wait_timeout = 2; c.httpd.close_fn = gone; c.cacert_pem = cert_start; c.cacert_len = size_t(cert_end - cert_start); c.prvtkey_pem = key_start; c.prvtkey_len = size_t(key_end - key_start);
    httpd_handle_t s = nullptr; if (httpd_ssl_start(&s, &c) != ESP_OK) return false;
    server = s; app->phone.speaker.bell = bell;
    httpd_uri_t p = {}; p.uri = "/"; p.method = HTTP_GET; p.handler = page; httpd_uri_t t = {}; t.uri = "/ws"; t.method = HTTP_GET; t.handler = talk; t.is_websocket = true;
    return httpd_register_uri_handler(s, &p) == ESP_OK && httpd_register_uri_handler(s, &t) == ESP_OK;
}
}
