#!/bin/bash
# SPDX-License-Identifier: CERN-OHL-W-2.0
# Makes the certificate and the password of the G2's Wi-Fi network, once, in ~/.config/g2-opv (not in the project), and pictures with codes for the phone.  What is already there stays.
set -eu; umask 077; D=${G2_SECRET:-~/.config/g2-opv}; mkdir -p "$D"
[ -s "$D/key.pem" ] || openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 800 -subj "/CN=Station G2" -addext "subjectAltName=IP:192.168.4.1" -addext "extendedKeyUsage=serverAuth" -keyout "$D/key.pem" -out "$D/cert.pem" 2> /dev/null
[ -s "$D/wifi.txt" ] || python3 -c "import secrets; print(''.join(secrets.choice('abcdefghjkmnpqrstuvwxyz23456789') for _ in range(14)))" > "$D/wifi.txt"
qrencode -s 9 -m 3 -o "$D/1-wifi.png" "WIFI:T:WPA;S:G2-OPV;P:$(cat "$D/wifi.txt");;"; qrencode -s 9 -m 3 -o "$D/2-page.png" "https://192.168.4.1/"; echo "ready in $D"
