# ESP-WordClock

*[English version](README.md)*

Eine Wortuhr, die die Zeit **auf die Minute genau** in leuchtenden Wörtern anzeigt, gebaut aus einem ESP32, einer 16×16-LED-Matrix (WS2812B) und einem Gehäuse aus dem 3D-Drucker.

**Druckdateien auf MakerWorld:** [Another WordClock, but with a Twist](https://makerworld.com/de/models/3904917-another-wordclock-but-with-a-twist)

**CAD-Modell (Onshape, kostenloses Konto nötig):** [WordClock V2](https://cad.onshape.com/documents/524081d4386993180ff65376/w/650f58854794e5c33bc2d2f1/e/a972b659291db6572bb08591)

![WordClock](docs/images/wordclock.jpg)

## Funktionen

- Drei Sprachen mit eigener Frontplatte: **Deutsch**, **Züri-Dütsch** und **Englisch**
- Der äussere LED-Ring zeigt die Sekunden, in verschiedenen Darstellungen
- Uhrzeit über NTP, Sommerzeit automatisch
- Weboberfläche auf Deutsch oder Englisch: WLAN, Sprache, Farbe, Helligkeit, Nachtmodus, Laufschrift
- Zeitgesteuerte **Darstellungstexte** mit Animationen: Datum, Jahreszahl, Countdown, Feuerwerk, Rentierschlitten
- Weboberfläche und Firmware-Update über WLAN mit Passwort geschützt

## Hardware

| Menge | Bauteil |
|---|---|
| 1 | ESP32-Entwicklungsboard (ESP32-WROOM-32) |
| 1 | LED-Matrix 16×16 (WS2812B) |
| 1 | Pegelwandler 4-Kanal (BSS138), 3.3 V → 5 V |
| 1 | USB-C-Anschlussplatine (nur Strom) |
| 1 | Kondensator 470 µF / 10 V |
| 1 | Widerstand 470 Ω (Datenleitung) |
| 1 | Widerstand 1 kΩ (Pull-up auf der 5-V-Seite des Wandlers) |
| 1 | Lötplatine im Breadboard-Design, Schraubklemmen, Buchsenleisten, Draht |
| 8 | Magnete 10 × 3 mm (Frontplatte) |
| 4 | M3-Schmelzgewinde und Schrauben M3 × 30 mm |
| 1 | Schraube M3 × 6 mm (Platine) |
| 1 | USB-Netzteil 5 V und Kabel |

Die Datenleitung der LEDs liegt an **GPIO 13**. Das Verdrahtungsbild findest Du in der [Bauanleitung](docs/WordClock_Anleitung_DE.pdf).

> **Warnung:** Vor dem ersten Einschalten alle Verbindungen auf Kurzschluss prüfen. Nie das USB-Kabel des ESP32 und die Stromversorgung gleichzeitig anschliessen.

## 3D-Druck

| Datei | Inhalt | Düse | Schichthöhe |
|---|---|---|---|
| [`WordClock V2.3mf`](3d/WordClock%20V2.3mf) | Gehäuse (Raster, Rückwand, Deckel, Fuss) und Frontplatten | 0.4 mm | 0.2 mm |
| [`Frontplate 2mm Nozzle V3.3mf`](3d/Frontplate%202mm%20Nozzle%20V3.3mf) | Frontplatten in drei Sprachen, feinere Buchstaben | **0.2 mm** | 0.1 mm |

Material ist PETG: eine deckende Farbe für die Platte und eine durchscheinende für die Buchstaben. Die Dateien sind für Bambu Studio eingerichtet (Bambu Lab H2C).

## Firmware

1. Arduino IDE 2 und das Board-Paket **esp32** von Espressif installieren (getestet mit 3.3.12).
2. Die Bibliothek **Adafruit NeoPixel** installieren.
3. [`firmware/WordClock/WordClock.ino`](firmware/WordClock/WordClock.ino) öffnen, **ESP32 Dev Module** wählen und hochladen.

Die Zeitzone ist auf Mitteleuropa eingestellt (`TZ_INFO` im Sketch).

Der Code erwartet eine Matrix, deren erste LED **unten links** liegt und deren Zeilen schlangenförmig verlaufen.

## Erster Start

1. Die Uhr öffnet das offene WLAN `ESP-WordClock`. Damit verbinden.
2. `http://192.168.4.1` öffnen und mit `WORDCLOCK` anmelden.
3. Das eigene WLAN eintragen und ein eigenes Passwort setzen.

Danach ist die Uhr unter `http://esp-wordclock.local` oder unter ihrer IP-Adresse erreichbar, die sie nach dem Start als Laufschrift zeigt.

Ist das gespeicherte WLAN beim Start nicht erreichbar, öffnet die Uhr wieder ihr eigenes Netz und **setzt das Passwort auf** `WORDCLOCK` zurück.

## Update über WLAN

In der Arduino IDE *Sketch → Kompilierte Binärdatei exportieren* wählen, dann:

```
curl.exe -u x -F "firmware=@WordClock.ino.bin" http://<IP-Adresse>/update
```

`curl` fragt nach dem Passwort der Weboberfläche; der Benutzername `x` spielt keine Rolle.

## Lizenz

- Quellcode: [MIT](LICENSE)
- 3D-Modelle, Anleitungen und Bilder: [CC BY-NC-SA 4.0](LICENSE-3D-and-docs.md)

Die Firmware wurde mit Hilfe von Claude (Anthropic) geschrieben.
