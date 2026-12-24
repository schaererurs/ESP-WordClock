# ESP-WordClock

*[Deutsche Version](README.de.md)*

A word clock that tells the time **to the minute** in illuminated words, built from an ESP32, a 16×16 WS2812B LED matrix and a 3D-printed enclosure.

**Print files on MakerWorld:** [Another WordClock, but with a Twist](https://makerworld.com/en/models/3904917-another-wordclock-but-with-a-twist)

**CAD model (Onshape, free account required):** [WordClock V2](https://cad.onshape.com/documents/524081d4386993180ff65376/w/650f58854794e5c33bc2d2f1/e/a972b659291db6572bb08591)

![WordClock](docs/images/wordclock.jpg)

## Features

- Three clock languages with their own front plate: **German**, **Swiss German** (Züri-Dütsch) and **English**
- Outer LED ring shows the seconds, in several styles
- Time via NTP, automatic daylight saving time
- Web interface in German or English: Wi-Fi, language, colour, brightness, night mode, scrolling text
- Scheduled **display texts** with animations: date, year, countdown, fireworks, reindeer sleigh
- Password-protected web interface and firmware update over Wi-Fi

## Hardware

| Qty | Part |
|---|---|
| 1 | ESP32 development board (ESP32-WROOM-32) |
| 1 | WS2812B LED matrix 16×16 |
| 1 | 4-channel level shifter (BSS138), 3.3 V → 5 V |
| 1 | USB-C breakout board (power only) |
| 1 | Capacitor 470 µF / 10 V |
| 1 | Resistor 470 Ω (data line) |
| 1 | Resistor 1 kΩ (pull-up on the 5 V side of the shifter) |
| 1 | Prototyping board in breadboard layout, screw terminals, headers, wire |
| 8 | Magnets 10 × 3 mm (front plate) |
| 4 | M3 heat-set inserts and M3 × 30 mm screws |
| 1 | M3 × 6 mm screw (board) |
| 1 | 5 V USB power supply and cable |

The LED data line is on **GPIO 13**.

![Wiring on the prototyping board](docs/images/wiring.jpg)

> **Warning:** Check all connections for short circuits before powering up. Never connect the ESP32's USB port and the power USB at the same time.

## 3D printing

| File | Contents | Nozzle | Layer height |
|---|---|---|---|
| [`WordClock V2.3mf`](3d/WordClock%20V2.3mf) | Enclosure (grid, back panel, cover, stand) and front plates | 0.4 mm | 0.2 mm |
| [`Frontplate 2mm Nozzle V3.3mf`](3d/Frontplate%202mm%20Nozzle%20V3.3mf) | Front plates in three languages, finer letters | **0.2 mm** | 0.1 mm |

Material is PETG: an opaque colour for the plate and a translucent one for the letters. The files are set up for Bambu Studio (Bambu Lab H2C).

## Firmware

1. Install the Arduino IDE 2 and the **esp32** board package by Espressif (tested with 3.3.12).
2. Install the library **Adafruit NeoPixel**.
3. Open [`firmware/WordClock/WordClock.ino`](firmware/WordClock/WordClock.ino), select **ESP32 Dev Module** and upload.

The time zone is set to Central Europe (`CET-1CEST,M3.5.0,M10.5.0/3`); change `TZ_INFO` in the sketch for other places.

The code expects a matrix whose first LED is at the **bottom left** and whose rows run in a serpentine pattern. If your panel differs, adapt the LED mapping.

## First start

1. The clock opens the open Wi-Fi network `ESP-WordClock`. Connect to it.
2. Open `http://192.168.4.1` and log in with `WORDCLOCK`.
3. Enter your Wi-Fi and set your own password.

Afterwards the clock is reachable at `http://esp-wordclock.local` or at its IP address, which it shows as scrolling text after start-up.

When the saved Wi-Fi is not reachable at start-up, the clock opens its own network again and **resets the password** to `WORDCLOCK`.

## Update over Wi-Fi

In the Arduino IDE choose *Sketch → Export Compiled Binary*, then:

```
curl.exe -u x -F "firmware=@WordClock.ino.bin" http://<IP address>/update
```

`curl` asks for the web password; the user name `x` is ignored.

## Manual

- [Assembly instructions (English, PDF)](docs/WordClock_Manual_EN.pdf)
- [Bauanleitung (Deutsch, PDF)](docs/WordClock_Anleitung_DE.pdf)

## Licence

- Source code: [MIT](LICENSE)
- 3D models, manuals and images: [CC BY-NC-SA 4.0](LICENSE-3D-and-docs.md)

The firmware was written with the help of Claude (Anthropic).
