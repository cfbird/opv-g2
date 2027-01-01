# The spectrum, in both directions

Measured 2026-12-31 at 925.1 MHz in one room. The G2 sent at its lowest power (-9 dBm at the chip) with the supply of its amplifier off; the other radio was a USRP B210 with a 902-928 MHz filter.

![The G2 and the B210, each received by the other](both-ways.png)

The G2's signal fits the calculated MSK spectrum: the main part and the second side lobes agree, the first side lobes are about 1.5 dB higher than calculated. In the other direction the G2 delivers one bit per sample, so this picture cannot show weak spurs of the B210.

## Does the G2 send anything else?

![Search for spurs of the G2](g2-spurs.png)

Nothing was found, within these limits:

| | |
|---|---|
| Range | 1300 kHz below to 700 kHz above the station, except for the 100 kHz on each side of it |
| Steady shifted copies of the signal | none above -55 dB |
| Copies whose frequency wanders by up to 10 Hz | none above about -50 dB; artificial ones added to the recording were found there |
| Left out | +-400 Hz around the frequencies where the receiver's own products fall |
| **Not measured** | **the amplifier with its supply on, harmonics (1850 and 2775 MHz; the filter blocks them), the rest of the band** |

The amplifier is where most spurs and harmonics would come from. Measure it, with enough attenuation, before using its power.

## What the receiver adds

All the copies that can be seen are made in the B210. With a master clock of 34.688 MHz it makes a tone of its own: 80 times the clock is 2775.04 MHz, 640 kHz beside three times the receive frequency of 924.8 MHz. The tone is there without an antenna, moves three times as far as the tuning, and is gone with a clock of 32 MHz. With a station present, more appears, in dB against the station at gain 65:

| From the station | | |
|---|---|---|
| -640 kHz | copy, shifted by the same amount as the tone | -22 |
| -1238 kHz | the same, mirrored about the receive centre | -24 |
| -598 kHz | plain mirror image | -40 |
| -1196 kHz | third harmonic of I and Q | -47 |
| -870 and -1008 kHz | thin lines: the square of the signal, mirrored, and shifted by twice the tone | about -40 |

The mirrored ones share a centre 0.8 Hz beside the displayed receive frequency, which is the receiver's real oscillator; the sender cannot know it. At gain 50 the copies are 8 to 10 dB weaker against the station. Why they are so strong is not understood.

For measuring spurs with a B210, therefore: choose a clock without such a tone (here 32 MHz), and measure at two receive frequencies. Real spurs stay where they are, the receiver's own ones move.
