# opv-g2

Firmware that turns a [Station G2](https://wiki.uniteng.com/meshtastic/station-g2), a Meshtastic node with an ESP32-S3 and an SX1262 LoRa chip, into a transceiver for [Opulent Voice](https://github.com/OpenResearchInstitute/opv-cxx-demod), the digital voice mode of [Open Research Institute](https://www.openresearch.institute/) (ORI). An independent hobby project, not an ORI release.

## What works

| | |
|---|---|
| Test frames on 925.1 MHz, received with a USRP B210 and ORI's receiver | 125 of 125 |
| Ten seconds of recorded speech, the same way | 244 of 244 frames, byte for byte |
| Callsign in Morse after every transmission | clean, read off the recording |
| **A phone as the microphone, over the G2's own Wi-Fi** | works: a phone's voice over a few metres to a B210, 283 of 283 frames in 11 s, and the callsign in Morse after it. With the signal only 3 to 5 dB above the noise, 9 of 178 and 7 of 541 frames were lost |
| **The G2 as a receiver**: it records one-bit samples from an undocumented register, a computer decodes them. Test frames from a USRP B210 in the same room, on 925.1 MHz | **200 of 200**, bit for bit; none of 200 when the B210 sent 10 dB less |
| **The G2 decodes by itself, live** ([`hearer.h`](firmware/src/hearer.h)): the same test frames from the B210 once more, no computer involved in receiving | **200 of 200**, bit for bit and in order, with less than half of one of its two processor cores |
| **Received speech on the phone**: a recording played into the G2's receiver, then over its encrypted Wi-Fi page | loud and clear on an Android phone; with the G2 as its own phone (`selftest.h`) 200 of 200 sound packets, unchanged |
| **Speech live from the air**: a B210 in the same room sends, the G2 decodes and passes it on to the phone that is listening | 200 of 200 frames, bit for bit, all with sound |

All tests on the air were a few metres indoors. Where the G2 was sending, it was at the chip's lowest power, with the amplifier switched off. They say nothing about range.

<img src="docs/phone.png" width="260" alt="The phone page: callsign, a button to listen, who is talking, sound level, and a large button to hold while talking">

## How it fits a LoRa chip

An SX1262 can send plain frequency-shift keying, and with the right numbers that is exactly the MSK of Opulent Voice: 54,200 bit/s, ±13,550 Hz. But one packet of the chip holds at most 263 bytes, and an Opulent Voice frame has 271. So each frame goes out as one packet every 40 ms, and its last 64 of 2,168 bits are never sent. The receiver's error correction fills them in: ORI's receiver, unchanged, decodes every frame.

One packet that never ends would be nicer. A trick that works in ST's STM32WL, which has the same radio, does **not** work here: after 255 bytes the SX1262 sends the last byte over and over. [What we measured, what others found out about this chip, and how the G2 could receive as well](docs/sx1262.md). [Its spectrum, and a search for spurs](docs/spectrum.md).

## Before you use it

- **You need an amateur radio licence.** The firmware sends nothing without a callsign, and only between 902.1 and 927.9 MHz.
- **It replaces Meshtastic** on the board. `tools/board.sh` insists on a complete, compared backup first and can write it back. (Writing it back has not been tried on a real board yet.)
- **The amplifier is powerful.** On a computer's 5 V USB port it has no supply, and hardly anything comes out. Start there, with an antenna or a 50 Ω load connected. Above −5 dBm at the chip the firmware asks for a `yes`.
- The transmitter stops when the phone lets go or falls silent for 0.4 s, after 2 minutes (1 minute above +10 dBm at the chip), with the button on the G2, or by the chip's own timer if the program hangs.

## Build and use

Next to this project belong [dvbs2-fpga](https://github.com/cfbird/dvbs2-fpga) (its speech tools) and [opv-fpga](https://github.com/cfbird/opv-fpga) (run its `get-ori.sh` for ORI's receiver); only the tests and the listening program need them.

    python3 -m venv ~/.local/share/g2-tools/venv && ~/.local/share/g2-tools/venv/bin/pip install platformio
    tools/build.sh              # makes a Wi-Fi password and a certificate in ~/.config/g2-opv, then the firmware (fetches about 2.5 GB the first time)
    tools/board.sh backup       # the G2 on USB; reads all 16 MB and compares
    tools/board.sh flash
    python3 tools/g2.py "call N0CALL" "status" "test 5"

**With a phone:** join the network G2-OPV and open https://192.168.4.1. `~/.config/g2-opv` has a picture with a code for each. The browser warns once, because the certificate is home-made. If the phone prefers its mobile data, switch that off. It needs a browser that can make Opus itself (WebCodecs `AudioEncoder`): recent Chrome on Android, or Safari from iOS 26. Safari may also refuse the live connection to a home-made certificate; not tried.

**Listen** on that page plays what the G2 receives, a good quarter of a second late, and says who is talking. It needs neither a callsign nor the microphone. If the level moves and nothing is heard, the phone is sending the sound elsewhere: look at the media volume and at Bluetooth. Pressing the talk button interrupts it, as on any handheld radio, and so does the callsign in Morse. The button on the G2 ends it. To try it without a transmitter: `sim/spoken.py` makes a recording of speech as the chip would hear it, and `sim/put.py FILE.signs replay` has the G2 receive it.

**The G2 as a receiver**: `python3 tools/record.py NAME seconds=10` has the G2 record what it hears, up to 30 seconds, fetches it and decodes it. It transmits nothing. `tools/send.py` makes a B210 send something to hear. [How it works](docs/sx1262.md#the-g2-as-a-receiver).

**The G2 on its own**: `listen` over USB (`python3 tools/g2.py listen`, or any serial terminal). It says who is heard, how many frames came and how many had sound in them; `listen all` prints the frames, `quiet` ends it.

**Listening with a B210:** `python3 tools/hear.py` receives with a B210 and plays each transmission when it is over. `iq=FILE` also keeps everything the B210 hears, the Morse included; `file=FILE` plays it again.

## Where to find what

| Folder | What is in it |
|---|---|
| `firmware/src/` | `frame.h` 134 bytes to the 271 on the air; `sx1262.h` the chip's commands; `sender.h` the two ways of sending, and Morse; `phone.h`, `web.h`, `page.html` the phone; `app.h` commands over USB and the safety rules; `signs.h`, `ear.h` the one-bit samples; `hearer.h` the receiver; `selftest.h` only for a test on the board; `main.cpp` pins and clock |
| `sim/` | the same code on a computer, with a simulated SX1262 that complains about wrong commands. `check.py`: through noise to two receivers; `talk.cpp`: 25 situations with the phone; `page.py`: the page in a real browser, talking and listening; `signs.cpp`, `listen.py`: receiving, from the two pins to the decoded frames; `hear.py`: how weak a signal the G2's own receiver can use, against two others; `live.py`: two stations heard live; `speaker.cpp`: from the air to the phone; `selftest.py`: the same on the real G2, which is its own phone; `put.py`: a recording into the real G2 and its answer compared; `bursts.py`: transmissions that come and go, and a neighbour; `traps.cpp`: inputs that once fooled it; `fuzz.cpp`: senseless input; `quality.cpp`: how it tells frames from noise; `receive.py`, `steer.py`: the calculations in docs/sx1262.md |
| `tools/` | build, backup and flash, USB commands, making and hearing speech |

    mkdir -p build && for p in run app talk signs board hear traps speaker; do g++ -std=c++17 -O2 -o build/$p sim/$p.cpp; done
    python3 sim/check.py && build/app < sim/rules.txt | diff - sim/rules.expected && build/talk && build/signs && build/traps && build/speaker && python3 sim/listen.py && python3 sim/live.py
    python3 sim/hear.py 200; python3 sim/bursts.py

## Licence

[CERN-OHL-W-2.0](LICENSE), like the sister project dvbs2-fpga.
