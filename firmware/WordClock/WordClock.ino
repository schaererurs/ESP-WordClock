#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Update.h>
#include <time.h>
#include <Adafruit_NeoPixel.h>
#include "Font5x7.h"
#include "Font3x5.h"
#include "WordsEn.h"

// DE: Eigenes WLAN (Access Point) ohne Passwort als Fallback, falls kein WLAN
//     gespeichert ist oder die Verbindung fehlschlaegt. IP im AP-Modus: 192.168.4.1.
// EN: Own WiFi (access point) without password as a fallback if no network is
//     stored or the connection fails. IP address in AP mode: 192.168.4.1.
static const char *AP_SSID = "ESP-WordClock";
static const char *MDNS_HOSTNAME = "esp-wordclock";
static const unsigned long STA_CONNECT_TIMEOUT_MS = 15000;

// DE: Zugangspasswort fuer Weboberflaeche und Firmware-Upload,
//     gespeichert in NVS unter "adminpw".
// EN: Access password for the web interface and firmware upload,
//     stored in NVS as "adminpw".
static const char *DEFAULT_ADMIN_PASSWORD = "WORDCLOCK";
String adminPassword = DEFAULT_ADMIN_PASSWORD;

// DE: Ein Eintrag der Tabelle "Darstellungstexte".
// EN: One entry of the "display texts" table.
enum ShowAnimation : uint8_t { ANIM_NONE, ANIM_DATE, ANIM_COUNTDOWN, ANIM_FIREWORK, ANIM_YEAR, ANIM_SLEIGH };
static const int SHOW_ANIMATIONS = 3;  // Animationsfelder je Eintrag / animation slots per entry
struct Show {
  char type;            // 'D' taeglich / daily, 'W' Wochentag / weekday, 'M' monatlich / monthly, 'F' Datum / date
  uint8_t day;          // 'W': 0 = Sonntag / Sunday ... 6, 'M' + 'F': Tag im Monat / day of month
  uint8_t month;        // 'F'
  uint16_t year;        // 'F', 0 = jedes Jahr / every year
  uint32_t start;       // Startzeit, Sekunden ab Mitternacht / start time, seconds after midnight
  uint32_t interval;    // Wiederholung alle ... Sekunden, 0 = keine / repeat every ... seconds, 0 = never
  uint16_t repeats;     // max. Wiederholungen pro Tag, 0 = unbegrenzt / max. repeats per day, 0 = no limit
  uint16_t duration;    // Sekunden / seconds
  uint8_t animation[SHOW_ANIMATIONS];  // ShowAnimation
  String line1, line2;  // interne Zeichencodes / internal character codes
  String row;           // Originalzeile, zum Wiedererkennen / source line, to recognise it
};

WebServer server(80);
Preferences prefs;

bool staConnected = false;

// DE: NTP liefert UTC, die POSIX-TZ-Regel rechnet in mitteleuropaeische Zeit um,
//     inkl. Sommer-/Winterzeit, ganz ohne externen Geolocation-Dienst.
// EN: NTP delivers UTC, the POSIX TZ rule converts it to Central European Time
//     including daylight saving, without any external geolocation service.
static const char *NTP_SERVER1 = "pool.ntp.org";
static const char *NTP_SERVER2 = "time.google.com";
static const char *TZ_INFO = "CET-1CEST,M3.5.0,M10.5.0/3";

static const int MATRIX_BLOCK_COUNT_DE = 48;
static const int MATRIX_BLOCK_COUNT_ZUERI = 47;
static const char *DEFAULT_ACCENT_COLOR = "#d32f2f";
String accentColor = DEFAULT_ACCENT_COLOR;

static const char *DEFAULT_SECOND_STYLE = "opacity";
String secondStyle = DEFAULT_SECOND_STYLE;

static const char *DEFAULT_LANGUAGE = "de";
String language = DEFAULT_LANGUAGE;
String uiLanguage = "de";  // Sprache der Weboberflaeche / language of the web interface: "de", "en" (NVS "uilang")

// DE: WS2812B-Matrix 16x16. Datenleitung ueber Pegelwandler (3.3V -> 5V) an GPIO 13.
// EN: WS2812B matrix 16x16. Data line via level shifter (3.3V -> 5V) on GPIO 13.
static const int LED_PIN = 13;
static const int LED_COUNT = 256;
static const uint8_t DEFAULT_BRIGHTNESS_PCT = 25;   // Standard-Helligkeit in % / default brightness in %
uint8_t brightnessPct = DEFAULT_BRIGHTNESS_PCT;

// DE: Nachtmodus: von [von, bis) wird die ganze Matrix gedimmt, 0 % = aus.
// EN: Night mode: the whole matrix is dimmed within [from, to), 0 % = off.
bool nightEnabled = false;
uint16_t nightFromMin = 22 * 60;
uint16_t nightToMin = 6 * 60;
uint8_t nightBrightnessPct = 5;

// DE: Laufschrift-Geschwindigkeit: Stufe 1 (langsam) bis 10 (schnell).
// EN: Scrolling speed: level 1 (slow) to 10 (fast).
static const uint8_t DEFAULT_SCROLL_LEVEL = 5;
uint8_t scrollLevel = DEFAULT_SCROLL_LEVEL;
static const uint8_t DEFAULT_MSG_DURATION_SEC = 15;  // Dauer der WLAN-Meldung / duration of the WiFi message
uint8_t msgDurationSec = DEFAULT_MSG_DURATION_SEC;
bool fontSmall = false;                               // false = 5x7, true = 3x5
static const uint32_t LED_MAX_MILLIAMPS = 1000;     // Strombegrenzung / current limit (breadboard, power supply)
static const bool LED_BOOT_TEST = true;             // LED-Test beim Start / LED test at boot
Adafruit_NeoPixel pixels(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
bool ledDirty = true;
int lastLedKey = -1;

static const char INDEX_HTML[] PROGMEM = R"WCPAGE(
<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP-WordClock</title>
<style>
  html {
    --active-color: #d32f2f;
  }
  html, body {
    margin: 0;
    padding: 0;
    height: 100%;
    background: #1565C0;
    color: #ffffff;
    font-family: -apple-system, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
  }
  body {
    height: 100vh;
    height: 100dvh;
    display: flex;
    flex-direction: column;
    overflow: hidden;
    box-sizing: border-box;
  }
  .topbar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 16px 20px;
    box-sizing: border-box;
    flex-shrink: 0;
  }
  .title {
    font-size: 1.5rem;
    font-weight: 600;
    text-align: left;
  }
  .icon-btn {
    background: none;
    border: none;
    padding: 4px;
    cursor: pointer;
    line-height: 0;
  }
  .icon-btn svg {
    width: 28px;
    height: 28px;
    fill: #ffffff;
  }
  .divider {
    height: 2px;
    width: 100%;
    background: #ffffff;
    border: none;
    margin: 0;
    flex-shrink: 0;
  }
  .content {
    padding: 24px 20px;
    box-sizing: border-box;
    flex: 1;
    display: flex;
    flex-direction: column;
    min-height: 0;
    overflow: auto;
  }
  .hidden {
    display: none !important;
  }
  .matrix-page {
    flex: 1;
    display: flex;
    flex-direction: column;
    min-height: 0;
  }
  .matrix-wrap {
    flex: 1;
    min-height: 0;
    min-width: 0;
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 8px;
    box-sizing: border-box;
    container-type: size;
  }
  .field {
    margin-bottom: 16px;
  }
  .field label {
    display: block;
    margin-bottom: 4px;
    font-size: 0.9rem;
    opacity: 0.85;
  }
  select, input[type="password"], input[type="time"], input[type="text"], input[type="number"] {
    width: 100%;
    box-sizing: border-box;
    background: rgba(255, 255, 255, 0.15);
    color: #ffffff;
    border: 1px solid rgba(255, 255, 255, 0.6);
    border-radius: 4px;
    padding: 8px;
    font-size: 1rem;
  }
  select option {
    color: #000000;
  }
  .primary-btn {
    background: #ffffff;
    color: #1565C0;
    border: none;
    border-radius: 4px;
    padding: 10px 18px;
    font-weight: 600;
    font-size: 1rem;
    cursor: pointer;
  }
  .text-btn {
    background: none;
    border: none;
    color: #ffffff;
    text-decoration: underline;
    cursor: pointer;
    padding: 4px 0;
    font-size: 0.9rem;
    margin-bottom: 16px;
  }
  #wifi-status, #save-result {
    font-size: 0.9rem;
    opacity: 0.9;
  }
  .clock {
    font-size: 3.2rem;
    font-weight: 300;
    letter-spacing: 2px;
    text-align: center;
    margin-top: 16px;
    flex-shrink: 0;
  }
  .matrix {
    display: grid;
    grid-template-columns: repeat(16, minmax(0, 1fr));
    grid-template-rows: repeat(16, minmax(0, 1fr));
    gap: 0;
    width: min(100cqw, 100cqh);
    height: min(100cqw, 100cqh);
    container-type: inline-size;
    background: #000000;
    box-sizing: border-box;
    padding: 6px;
    border-radius: 6px;
  }
  .matrix-cell {
    aspect-ratio: 1 / 1;
    color: #3d3d3d;
    display: flex;
    align-items: center;
    justify-content: center;
    font-size: 4cqw;
    font-weight: 600;
    min-width: 0;
  }
  .matrix-cell.active {
    color: var(--active-color);
    font-weight: 800;
  }
  .matrix-cell .dot {
    width: 55%;
    height: 55%;
    border-radius: 50%;
    background: #333333;
  }
  .matrix-cell.second-active .dot {
    background: var(--active-color);
  }
  html:not(.dim-mode-size):not(.sec-complement) .matrix-cell.second-active:not(.sec-major) .dot {
    opacity: 0.5;
  }
  html.sec-complement .matrix-cell.second-active.sec-major .dot {
    background: var(--complement-color, #2fd3d3);
  }
  /* DE: Waehrend Laufschrift oder Darstellung zeigt die Matrix nur das Bild der Uhr.
     EN: While a ticker or display is running, the matrix only shows the picture of the clock. */
  .matrix.showing .matrix-cell {
    color: #222222;
    font-weight: 800;
  }
  .matrix.showing .matrix-cell.lit {
    text-shadow: 0 0 0.45em currentColor, 0 0 0.9em currentColor;
  }
  .matrix.showing .matrix-cell .dot {
    width: 55% !important;
    height: 55% !important;
    opacity: 1 !important;
    background: #222222 !important;
  }
  .matrix.showing .matrix-cell.lit .dot {
    box-shadow: 0 0 6px 1px rgba(255, 255, 255, 0.35);
  }
  html.dim-mode-size .matrix-cell:not(.sec-major) .dot {
    width: 39.3%;
    height: 39.3%;
  }
  .color-field {
    display: flex;
    align-items: center;
    gap: 12px;
    margin-bottom: 16px;
  }
  .night-times {
    display: flex;
    gap: 12px;
  }
  .night-times > div {
    flex: 1;
  }
  .field.check-field label {
    display: flex;
    align-items: center;
    gap: 8px;
    font-size: 1rem;
    opacity: 1;
    cursor: pointer;
  }
  input[type="checkbox"] {
    width: 20px;
    height: 20px;
    margin: 0;
  }
  input[type="range"] {
    width: 100%;
    box-sizing: border-box;
    margin: 4px 0;
    cursor: pointer;
  }
  .topbar-actions {
    display: flex;
    align-items: center;
    gap: 10px;
  }
  .ui-lang {
    width: auto;
    padding: 4px 6px;
    font-size: 0.9rem;
  }
  .config-view {
    width: 100%;
    max-width: 480px;
    margin: 0 auto;
  }
  .menu-item {
    display: block;
    width: 100%;
    text-align: left;
    background: rgba(255, 255, 255, 0.15);
    color: #ffffff;
    border: 1px solid rgba(255, 255, 255, 0.6);
    border-radius: 6px;
    padding: 14px 16px;
    margin-bottom: 12px;
    font-size: 1.1rem;
    font-weight: 600;
    cursor: pointer;
  }
  .menu-item small {
    display: block;
    font-size: 0.85rem;
    font-weight: 400;
    opacity: 0.85;
    margin-top: 2px;
  }
  input::placeholder {
    color: rgba(255, 255, 255, 0.6);
  }
  table.shows {
    width: 100%;
    border-collapse: collapse;
    margin-bottom: 16px;
  }
  .shows th, .shows td {
    text-align: left;
    vertical-align: top;
    padding: 8px 4px;
    border-bottom: 1px solid rgba(255, 255, 255, 0.4);
    overflow-wrap: anywhere;
  }
  .shows td:first-child {
    font-weight: 600;
    width: 34%;
  }
  .shows td small {
    display: block;
    font-weight: 400;
    opacity: 0.8;
  }
  .shows td:last-child {
    text-align: right;
    width: 1%;
    white-space: nowrap;
  }
  .shows td .text-btn {
    display: block;
    margin: 0 0 0 auto;
    padding: 1px 0;
  }
  .hint {
    display: block;
    margin-top: 4px;
    opacity: 0.85;
  }
  .order button {
    width: 34px;
    height: 30px;
    margin: 0 0 4px 4px;
    background: rgba(255, 255, 255, 0.15);
    color: #ffffff;
    border: 1px solid rgba(255, 255, 255, 0.6);
    border-radius: 4px;
    cursor: pointer;
  }
  .order button:disabled {
    opacity: 0.3;
    cursor: default;
  }
  .form-actions {
    display: flex;
    align-items: center;
    gap: 16px;
  }
  .form-actions .text-btn {
    margin-bottom: 0;
  }
  h2 {
    font-size: 1.15rem;
    margin: 0 0 12px;
  }
  h2.section {
    border-top: 1px solid rgba(255, 255, 255, 0.5);
    padding-top: 16px;
    margin-top: 16px;
  }
  input[type="color"] {
    width: 56px;
    height: 40px;
    padding: 0;
    border: 1px solid rgba(255, 255, 255, 0.6);
    border-radius: 4px;
    background: none;
    cursor: pointer;
  }
</style>
</head>
<body>
  <div class="topbar">
    <div class="title" id="page-title">ESP-WordClock</div>
    <div class="topbar-actions">
    <select id="ui-lang" class="ui-lang" aria-label="Sprache der Oberfläche">
      <option value="de">DE</option>
      <option value="en">EN</option>
    </select>
    <button class="icon-btn" id="icon-gear" title="Konfiguration" aria-label="Konfiguration">
      <svg viewBox="0 0 24 24"><path d="M19.14,12.94c0.04-0.3,0.06-0.61,0.06-0.94c0-0.32-0.02-0.64-0.07-0.94l2.03-1.58c0.18-0.14,0.23-0.41,0.12-0.61l-1.92-3.32c-0.12-0.22-0.37-0.29-0.59-0.22l-2.39,0.96c-0.5-0.38-1.03-0.7-1.62-0.94L14.4,2.81c-0.04-0.24-0.24-0.41-0.48-0.41h-3.84c-0.24,0-0.43,0.17-0.47,0.41L9.25,5.35C8.66,5.59,8.12,5.92,7.63,6.29L5.24,5.33c-0.22-0.08-0.47,0-0.59,0.22L2.74,8.87C2.62,9.08,2.66,9.34,2.86,9.48l2.03,1.58C4.84,11.36,4.82,11.69,4.82,12s0.02,0.64,0.07,0.94l-2.03,1.58c-0.18,0.14-0.23,0.41-0.12,0.61l1.92,3.32c0.12,0.22,0.37,0.29,0.59,0.22l2.39-0.96c0.5,0.38,1.03,0.7,1.62,0.94l0.36,2.54c0.05,0.24,0.24,0.41,0.48,0.41h3.84c0.24,0,0.44-0.17,0.47-0.41l0.36-2.54c0.59-0.24,1.13-0.56,1.62-0.94l2.39,0.96c0.22,0.08,0.47,0,0.59-0.22l1.92-3.32c0.12-0.22,0.07-0.47-0.12-0.61L19.14,12.94z M12,15.6c-1.98,0-3.6-1.62-3.6-3.6s1.62-3.6,3.6-3.6s3.6,1.62,3.6,3.6S13.98,15.6,12,15.6z"/></svg>
    </button>
    <button class="icon-btn hidden" id="icon-back" title="Zurueck" aria-label="Zurueck">
      <svg viewBox="0 0 24 24"><path d="M20,11H7.83l5.59-5.59L12,4l-8,8l8,8l1.41-1.41L7.83,13H20V11z"/></svg>
    </button>
    </div>
  </div>
  <hr class="divider">
  <div class="content">
    <div id="view-home" class="matrix-page">
      <div class="clock" id="clock">--:--:--</div>
      <div class="matrix-wrap">
      <div class="matrix" id="letter-matrix">
      <div class="matrix-cell" data-index="0" data-second="53"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="1" data-second="54"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="2" data-second="55"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="3" data-second="56"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="4" data-second="57"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="5" data-second="58"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="6" data-second="59"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="7" data-second="0"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="8" data-second="1"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="9" data-second="2"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="10" data-second="3"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="11" data-second="4"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="12" data-second="5"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="13" data-second="6"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="14" data-second="7"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="15" data-second="8"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="31" data-second="52"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="30"></div>
      <div class="matrix-cell letter-cell" data-index="29"></div>
      <div class="matrix-cell letter-cell" data-index="28"></div>
      <div class="matrix-cell letter-cell" data-index="27"></div>
      <div class="matrix-cell letter-cell" data-index="26"></div>
      <div class="matrix-cell letter-cell" data-index="25"></div>
      <div class="matrix-cell letter-cell" data-index="24"></div>
      <div class="matrix-cell letter-cell" data-index="23"></div>
      <div class="matrix-cell letter-cell" data-index="22"></div>
      <div class="matrix-cell letter-cell" data-index="21"></div>
      <div class="matrix-cell letter-cell" data-index="20"></div>
      <div class="matrix-cell letter-cell" data-index="19"></div>
      <div class="matrix-cell letter-cell" data-index="18"></div>
      <div class="matrix-cell letter-cell" data-index="17"></div>
      <div class="matrix-cell" data-index="16" data-second="9"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="32" data-second="51"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="33"></div>
      <div class="matrix-cell letter-cell" data-index="34"></div>
      <div class="matrix-cell letter-cell" data-index="35"></div>
      <div class="matrix-cell letter-cell" data-index="36"></div>
      <div class="matrix-cell letter-cell" data-index="37"></div>
      <div class="matrix-cell letter-cell" data-index="38"></div>
      <div class="matrix-cell letter-cell" data-index="39"></div>
      <div class="matrix-cell letter-cell" data-index="40"></div>
      <div class="matrix-cell letter-cell" data-index="41"></div>
      <div class="matrix-cell letter-cell" data-index="42"></div>
      <div class="matrix-cell letter-cell" data-index="43"></div>
      <div class="matrix-cell letter-cell" data-index="44"></div>
      <div class="matrix-cell letter-cell" data-index="45"></div>
      <div class="matrix-cell letter-cell" data-index="46"></div>
      <div class="matrix-cell sec-major" data-index="47" data-second="10"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="63" data-second="50"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="62"></div>
      <div class="matrix-cell letter-cell" data-index="61"></div>
      <div class="matrix-cell letter-cell" data-index="60"></div>
      <div class="matrix-cell letter-cell" data-index="59"></div>
      <div class="matrix-cell letter-cell" data-index="58"></div>
      <div class="matrix-cell letter-cell" data-index="57"></div>
      <div class="matrix-cell letter-cell" data-index="56"></div>
      <div class="matrix-cell letter-cell" data-index="55"></div>
      <div class="matrix-cell letter-cell" data-index="54"></div>
      <div class="matrix-cell letter-cell" data-index="53"></div>
      <div class="matrix-cell letter-cell" data-index="52"></div>
      <div class="matrix-cell letter-cell" data-index="51"></div>
      <div class="matrix-cell letter-cell" data-index="50"></div>
      <div class="matrix-cell letter-cell" data-index="49"></div>
      <div class="matrix-cell" data-index="48" data-second="11"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="64" data-second="49"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="65"></div>
      <div class="matrix-cell letter-cell" data-index="66"></div>
      <div class="matrix-cell letter-cell" data-index="67"></div>
      <div class="matrix-cell letter-cell" data-index="68"></div>
      <div class="matrix-cell letter-cell" data-index="69"></div>
      <div class="matrix-cell letter-cell" data-index="70"></div>
      <div class="matrix-cell letter-cell" data-index="71"></div>
      <div class="matrix-cell letter-cell" data-index="72"></div>
      <div class="matrix-cell letter-cell" data-index="73"></div>
      <div class="matrix-cell letter-cell" data-index="74"></div>
      <div class="matrix-cell letter-cell" data-index="75"></div>
      <div class="matrix-cell letter-cell" data-index="76"></div>
      <div class="matrix-cell letter-cell" data-index="77"></div>
      <div class="matrix-cell letter-cell" data-index="78"></div>
      <div class="matrix-cell" data-index="79" data-second="12"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="95" data-second="48"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="94"></div>
      <div class="matrix-cell letter-cell" data-index="93"></div>
      <div class="matrix-cell letter-cell" data-index="92"></div>
      <div class="matrix-cell letter-cell" data-index="91"></div>
      <div class="matrix-cell letter-cell" data-index="90"></div>
      <div class="matrix-cell letter-cell" data-index="89"></div>
      <div class="matrix-cell letter-cell" data-index="88"></div>
      <div class="matrix-cell letter-cell" data-index="87"></div>
      <div class="matrix-cell letter-cell" data-index="86"></div>
      <div class="matrix-cell letter-cell" data-index="85"></div>
      <div class="matrix-cell letter-cell" data-index="84"></div>
      <div class="matrix-cell letter-cell" data-index="83"></div>
      <div class="matrix-cell letter-cell" data-index="82"></div>
      <div class="matrix-cell letter-cell" data-index="81"></div>
      <div class="matrix-cell" data-index="80" data-second="13"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="96" data-second="47"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="97"></div>
      <div class="matrix-cell letter-cell" data-index="98"></div>
      <div class="matrix-cell letter-cell" data-index="99"></div>
      <div class="matrix-cell letter-cell" data-index="100"></div>
      <div class="matrix-cell letter-cell" data-index="101"></div>
      <div class="matrix-cell letter-cell" data-index="102"></div>
      <div class="matrix-cell letter-cell" data-index="103"></div>
      <div class="matrix-cell letter-cell" data-index="104"></div>
      <div class="matrix-cell letter-cell" data-index="105"></div>
      <div class="matrix-cell letter-cell" data-index="106"></div>
      <div class="matrix-cell letter-cell" data-index="107"></div>
      <div class="matrix-cell letter-cell" data-index="108"></div>
      <div class="matrix-cell letter-cell" data-index="109"></div>
      <div class="matrix-cell letter-cell" data-index="110"></div>
      <div class="matrix-cell" data-index="111" data-second="14"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="127" data-second="46"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="126"></div>
      <div class="matrix-cell letter-cell" data-index="125"></div>
      <div class="matrix-cell letter-cell" data-index="124"></div>
      <div class="matrix-cell letter-cell" data-index="123"></div>
      <div class="matrix-cell letter-cell" data-index="122"></div>
      <div class="matrix-cell letter-cell" data-index="121"></div>
      <div class="matrix-cell letter-cell" data-index="120"></div>
      <div class="matrix-cell letter-cell" data-index="119"></div>
      <div class="matrix-cell letter-cell" data-index="118"></div>
      <div class="matrix-cell letter-cell" data-index="117"></div>
      <div class="matrix-cell letter-cell" data-index="116"></div>
      <div class="matrix-cell letter-cell" data-index="115"></div>
      <div class="matrix-cell letter-cell" data-index="114"></div>
      <div class="matrix-cell letter-cell" data-index="113"></div>
      <div class="matrix-cell sec-major" data-index="112" data-second="15"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="128" data-second="45"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="129"></div>
      <div class="matrix-cell letter-cell" data-index="130"></div>
      <div class="matrix-cell letter-cell" data-index="131"></div>
      <div class="matrix-cell letter-cell" data-index="132"></div>
      <div class="matrix-cell letter-cell" data-index="133"></div>
      <div class="matrix-cell letter-cell" data-index="134"></div>
      <div class="matrix-cell letter-cell" data-index="135"></div>
      <div class="matrix-cell letter-cell" data-index="136"></div>
      <div class="matrix-cell letter-cell" data-index="137"></div>
      <div class="matrix-cell letter-cell" data-index="138"></div>
      <div class="matrix-cell letter-cell" data-index="139"></div>
      <div class="matrix-cell letter-cell" data-index="140"></div>
      <div class="matrix-cell letter-cell" data-index="141"></div>
      <div class="matrix-cell letter-cell" data-index="142"></div>
      <div class="matrix-cell" data-index="143" data-second="16"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="159" data-second="44"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="158"></div>
      <div class="matrix-cell letter-cell" data-index="157"></div>
      <div class="matrix-cell letter-cell" data-index="156"></div>
      <div class="matrix-cell letter-cell" data-index="155"></div>
      <div class="matrix-cell letter-cell" data-index="154"></div>
      <div class="matrix-cell letter-cell" data-index="153"></div>
      <div class="matrix-cell letter-cell" data-index="152"></div>
      <div class="matrix-cell letter-cell" data-index="151"></div>
      <div class="matrix-cell letter-cell" data-index="150"></div>
      <div class="matrix-cell letter-cell" data-index="149"></div>
      <div class="matrix-cell letter-cell" data-index="148"></div>
      <div class="matrix-cell letter-cell" data-index="147"></div>
      <div class="matrix-cell letter-cell" data-index="146"></div>
      <div class="matrix-cell letter-cell" data-index="145"></div>
      <div class="matrix-cell" data-index="144" data-second="17"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="160" data-second="43"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="161"></div>
      <div class="matrix-cell letter-cell" data-index="162"></div>
      <div class="matrix-cell letter-cell" data-index="163"></div>
      <div class="matrix-cell letter-cell" data-index="164"></div>
      <div class="matrix-cell letter-cell" data-index="165"></div>
      <div class="matrix-cell letter-cell" data-index="166"></div>
      <div class="matrix-cell letter-cell" data-index="167"></div>
      <div class="matrix-cell letter-cell" data-index="168"></div>
      <div class="matrix-cell letter-cell" data-index="169"></div>
      <div class="matrix-cell letter-cell" data-index="170"></div>
      <div class="matrix-cell letter-cell" data-index="171"></div>
      <div class="matrix-cell letter-cell" data-index="172"></div>
      <div class="matrix-cell letter-cell" data-index="173"></div>
      <div class="matrix-cell letter-cell" data-index="174"></div>
      <div class="matrix-cell" data-index="175" data-second="18"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="191" data-second="42"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="190"></div>
      <div class="matrix-cell letter-cell" data-index="189"></div>
      <div class="matrix-cell letter-cell" data-index="188"></div>
      <div class="matrix-cell letter-cell" data-index="187"></div>
      <div class="matrix-cell letter-cell" data-index="186"></div>
      <div class="matrix-cell letter-cell" data-index="185"></div>
      <div class="matrix-cell letter-cell" data-index="184"></div>
      <div class="matrix-cell letter-cell" data-index="183"></div>
      <div class="matrix-cell letter-cell" data-index="182"></div>
      <div class="matrix-cell letter-cell" data-index="181"></div>
      <div class="matrix-cell letter-cell" data-index="180"></div>
      <div class="matrix-cell letter-cell" data-index="179"></div>
      <div class="matrix-cell letter-cell" data-index="178"></div>
      <div class="matrix-cell letter-cell" data-index="177"></div>
      <div class="matrix-cell" data-index="176" data-second="19"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="192" data-second="41"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="193"></div>
      <div class="matrix-cell letter-cell" data-index="194"></div>
      <div class="matrix-cell letter-cell" data-index="195"></div>
      <div class="matrix-cell letter-cell" data-index="196"></div>
      <div class="matrix-cell letter-cell" data-index="197"></div>
      <div class="matrix-cell letter-cell" data-index="198"></div>
      <div class="matrix-cell letter-cell" data-index="199"></div>
      <div class="matrix-cell letter-cell" data-index="200"></div>
      <div class="matrix-cell letter-cell" data-index="201"></div>
      <div class="matrix-cell letter-cell" data-index="202"></div>
      <div class="matrix-cell letter-cell" data-index="203"></div>
      <div class="matrix-cell letter-cell" data-index="204"></div>
      <div class="matrix-cell letter-cell" data-index="205"></div>
      <div class="matrix-cell letter-cell" data-index="206"></div>
      <div class="matrix-cell sec-major" data-index="207" data-second="20"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="223" data-second="40"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="222"></div>
      <div class="matrix-cell letter-cell" data-index="221"></div>
      <div class="matrix-cell letter-cell" data-index="220"></div>
      <div class="matrix-cell letter-cell" data-index="219"></div>
      <div class="matrix-cell letter-cell" data-index="218"></div>
      <div class="matrix-cell letter-cell" data-index="217"></div>
      <div class="matrix-cell letter-cell" data-index="216"></div>
      <div class="matrix-cell letter-cell" data-index="215"></div>
      <div class="matrix-cell letter-cell" data-index="214"></div>
      <div class="matrix-cell letter-cell" data-index="213"></div>
      <div class="matrix-cell letter-cell" data-index="212"></div>
      <div class="matrix-cell letter-cell" data-index="211"></div>
      <div class="matrix-cell letter-cell" data-index="210"></div>
      <div class="matrix-cell letter-cell" data-index="209"></div>
      <div class="matrix-cell" data-index="208" data-second="21"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="224" data-second="39"><span class="dot"></span></div>
      <div class="matrix-cell letter-cell" data-index="225"></div>
      <div class="matrix-cell letter-cell" data-index="226"></div>
      <div class="matrix-cell letter-cell" data-index="227"></div>
      <div class="matrix-cell letter-cell" data-index="228"></div>
      <div class="matrix-cell letter-cell" data-index="229"></div>
      <div class="matrix-cell letter-cell" data-index="230"></div>
      <div class="matrix-cell letter-cell" data-index="231"></div>
      <div class="matrix-cell letter-cell" data-index="232"></div>
      <div class="matrix-cell letter-cell" data-index="233"></div>
      <div class="matrix-cell letter-cell" data-index="234"></div>
      <div class="matrix-cell letter-cell" data-index="235"></div>
      <div class="matrix-cell letter-cell" data-index="236"></div>
      <div class="matrix-cell letter-cell" data-index="237"></div>
      <div class="matrix-cell letter-cell" data-index="238"></div>
      <div class="matrix-cell" data-index="239" data-second="22"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="255" data-second="38"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="254" data-second="37"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="253" data-second="36"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="252" data-second="35"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="251" data-second="34"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="250" data-second="33"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="249" data-second="32"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="248" data-second="31"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="247" data-second="30"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="246" data-second="29"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="245" data-second="28"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="244" data-second="27"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="243" data-second="26"><span class="dot"></span></div>
      <div class="matrix-cell sec-major" data-index="242" data-second="25"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="241" data-second="24"><span class="dot"></span></div>
      <div class="matrix-cell" data-index="240" data-second="23"><span class="dot"></span></div>
      </div>
      </div>
    </div>
    <div id="view-menu" class="config-view hidden">
      <button type="button" class="menu-item" data-go="/config/basic"><span data-i18n="title_basic">Basiskonfiguration</span><small data-i18n="menu_basic_sub">WLAN und Zugangspasswort</small></button>
      <button type="button" class="menu-item" data-go="/config/display"><span data-i18n="title_display">Darstellung</span><small data-i18n="menu_display_sub">Sprache, Farbe, Helligkeit, Sekunden</small></button>
      <button type="button" class="menu-item" data-go="/config/ticker"><span data-i18n="title_ticker">Laufschrift</span><small data-i18n="menu_ticker_sub">Geschwindigkeit, Dauer, Schrift</small></button>
      <button type="button" class="menu-item" data-go="/config/shows"><span data-i18n="title_shows">Darstellungstexte</span><small data-i18n="menu_shows_sub">Datum und Texte zu festen Zeiten</small></button>
    </div>
    <div id="view-basic" class="config-view hidden">
      <h2 data-i18n="wifi">WLAN</h2>
      <p id="wifi-status">Status wird geladen...</p>
      <div class="field">
        <label for="ssid-select" data-i18n="wifi">WLAN</label>
        <select id="ssid-select"><option>Suche läuft...</option></select>
      </div>
      <button type="button" id="scan-btn" class="text-btn" data-i18n="rescan">Netzwerke neu suchen</button>
      <div class="field">
        <label for="wifi-password" data-i18n="password">Passwort</label>
        <input type="password" id="wifi-password" data-i18n-placeholder="wifi_pw" placeholder="WLAN-Passwort">
      </div>
      <button type="button" id="save-btn" class="primary-btn" data-i18n="save_connect">Speichern &amp; verbinden</button>
      <p id="save-result"></p>
      <button type="button" id="forget-btn" class="text-btn" data-i18n="forget">WLAN-Zugangsdaten vergessen</button>
      <h2 class="section" data-i18n="access_pw">Zugangspasswort</h2>
      <div class="field">
        <label for="admin-password" data-i18n="new_pw">Neues Passwort</label>
        <input type="password" id="admin-password" autocomplete="new-password">
      </div>
      <div class="field">
        <label for="admin-password2" data-i18n="repeat_pw">Passwort wiederholen</label>
        <input type="password" id="admin-password2" autocomplete="new-password">
      </div>
      <button type="button" id="admin-password-btn" class="primary-btn" data-i18n="save_pw">Passwort speichern</button>
      <p id="admin-password-result"></p>
    </div>
    <div id="view-display" class="config-view hidden">
      <div class="field">
        <label for="language-select" data-i18n="clock_lang">Sprache der Wortuhr</label>
        <select id="language-select">
          <option value="de">Deutsch</option>
          <option value="zueri">Züri-Dütsch</option>
          <option value="en">English</option>
        </select>
      </div>
      <div class="field color-field">
        <label for="accent-color" data-i18n="accent">Akzentfarbe</label>
        <input type="color" id="accent-color" value="#d32f2f">
      </div>
      <div class="field">
        <label for="brightness-range"><span data-i18n="brightness">Helligkeit der LEDs</span>: <span id="brightness-value">25</span> %</label>
        <input type="range" id="brightness-range" min="1" max="100" value="25">
      </div>
      <div class="field">
        <label for="second-style-select" data-i18n="seconds_style">Sekunden-Anzeige</label>
        <select id="second-style-select">
          <option value="opacity" data-i18n="dimmed">Abgedunkelt</option>
          <option value="size" data-i18n="smaller">Verkleinert</option>
          <option value="complement" data-i18n="complement">5er-Schritte in Komplementärfarbe</option>
        </select>
      </div>
      <h2 class="section" data-i18n="night">Nachtmodus</h2>
      <div class="field check-field">
        <label><input type="checkbox" id="night-enabled"> <span data-i18n="night_on">Nachtmodus aktiv</span></label>
      </div>
      <div class="field night-times">
        <div>
          <label for="night-from" data-i18n="from">Von</label>
          <input type="time" id="night-from" value="22:00">
        </div>
        <div>
          <label for="night-to" data-i18n="to">Bis</label>
          <input type="time" id="night-to" value="06:00">
        </div>
      </div>
      <div class="field">
        <label for="night-brightness"><span data-i18n="night_br">Helligkeit nachts</span>: <span id="night-brightness-value">5</span> % <span data-i18n="zero_off">(0 = aus)</span></label>
        <input type="range" id="night-brightness" min="0" max="100" value="5">
      </div>
    </div>
    <div id="view-ticker" class="config-view hidden">
      <div class="field">
        <label for="scroll-range"><span data-i18n="speed">Geschwindigkeit</span>: <span id="scroll-value">5</span> <span data-i18n="speed_hint">(1 = langsam, 10 = schnell)</span></label>
        <input type="range" id="scroll-range" min="1" max="10" value="5">
      </div>
      <div class="field">
        <label for="msg-duration"><span data-i18n="duration">Dauer der WLAN-Meldung</span>: <span id="msg-duration-value">15</span> s</label>
        <input type="range" id="msg-duration" min="5" max="60" value="15">
      </div>
      <div class="field">
        <label for="msg-font" data-i18n="font">Schrift</label>
        <select id="msg-font">
          <option value="0" data-i18n="font_large">Gross (5x7)</option>
          <option value="1" data-i18n="font_small">Klein (3x5)</option>
        </select>
      </div>
      <button type="button" id="scroll-test-btn" class="text-btn" data-i18n="ticker_test">Laufschrift testen</button>
    </div>
    <div id="view-shows" class="config-view hidden">
      <table class="shows">
        <thead><tr><th data-i18n="entry_title">Titel</th><th data-i18n="col_content">Inhalt</th><th></th></tr></thead>
        <tbody id="show-rows"></tbody>
      </table>
      <p class="hint" data-i18n="priority_hint">Reihenfolge = Priorität: Überschneiden sich Anzeigen, gewinnt die obere.</p>
      <p id="show-empty" class="hidden" data-i18n="no_entries">Noch keine Einträge.</p>
      <div class="form-actions">
        <button type="button" id="show-add" class="primary-btn" data-i18n="new_entry">Neuer Eintrag</button>
        <button type="button" id="show-stop" class="text-btn" data-i18n="stop_show">Anzeige stoppen</button>
      </div>
      <div id="show-form" class="hidden">
        <h2 class="section" id="show-form-title"></h2>
        <div class="field">
          <label for="sf-title" data-i18n="entry_title">Titel</label>
          <input type="text" id="sf-title" maxlength="40">
        </div>
        <div class="field">
          <label for="sf-type" data-i18n="col_when">Wann</label>
          <select id="sf-type">
            <option value="D" data-i18n="daily">Jeden Tag</option>
            <option value="W" data-i18n="weekday">Wochentag</option>
            <option value="M" data-i18n="monthly">1x pro Monat</option>
            <option value="F" data-i18n="fixed_date">Datum</option>
          </select>
        </div>
        <div class="field" id="sf-weekday-field">
          <label for="sf-weekday" data-i18n="weekday">Wochentag</label>
          <select id="sf-weekday">
            <option value="1" data-i18n="day1">Montag</option>
            <option value="2" data-i18n="day2">Dienstag</option>
            <option value="3" data-i18n="day3">Mittwoch</option>
            <option value="4" data-i18n="day4">Donnerstag</option>
            <option value="5" data-i18n="day5">Freitag</option>
            <option value="6" data-i18n="day6">Samstag</option>
            <option value="0" data-i18n="day0">Sonntag</option>
          </select>
        </div>
        <div class="field" id="sf-monthday-field">
          <label for="sf-monthday" data-i18n="day_of_month">Tag im Monat</label>
          <input type="number" id="sf-monthday" min="1" max="31">
        </div>
        <div class="field" id="sf-date-field">
          <label for="sf-date" data-i18n="date_label">Datum (TT.MM. = jedes Jahr, TT.MM.JJJJ = einmalig)</label>
          <input type="text" id="sf-date" placeholder="31.12.">
        </div>
        <div class="field">
          <label for="sf-start" data-i18n="start_time">Startzeit (hh:mm:ss)</label>
          <input type="text" id="sf-start" maxlength="8" placeholder="00:00:00">
        </div>
        <div class="field">
          <label for="sf-interval" data-i18n="interval">Wiederholen alle (hh:mm:ss, 00:00:00 = nie)</label>
          <input type="text" id="sf-interval" maxlength="8" placeholder="00:00:00">
        </div>
        <div class="field">
          <label for="sf-repeats" data-i18n="repeats">Anzahl Wiederholungen pro Tag (0 = unbegrenzt)</label>
          <input type="number" id="sf-repeats" min="0" max="9999" placeholder="0">
        </div>
        <div class="field">
          <label for="sf-duration" data-i18n="duration_s">Dauer der Anzeige (Sekunden)</label>
          <input type="number" id="sf-duration" min="1" max="3600">
        </div>
        <div class="field">
          <label for="sf-line1" data-i18n="line1">Text Zeile 1</label>
          <input type="text" id="sf-line1" maxlength="100">
        </div>
        <div class="field">
          <label for="sf-line2" data-i18n="line2">Text Zeile 2</label>
          <input type="text" id="sf-line2" maxlength="100">
        </div>
        <div class="field">
          <label for="sf-anim1">Animation 1</label>
          <select id="sf-anim1">
            <option value="" data-i18n="anim_none">Keine</option>
            <option value="date" data-i18n="anim_date">Datum</option>
            <option value="year" data-i18n="anim_year">Jahreszahl</option>
            <option value="firework" data-i18n="anim_firework">Feuerwerk</option>
            <option value="countdown" data-i18n="anim_countdown">Countdown + Feuerwerk</option>
            <option value="sleigh" data-i18n="anim_sleigh">Rentierschlitten</option>
          </select>
        </div>
        <div class="field">
          <label for="sf-anim2">Animation 2</label>
          <select id="sf-anim2">
            <option value="" data-i18n="anim_none">Keine</option>
            <option value="date" data-i18n="anim_date">Datum</option>
            <option value="year" data-i18n="anim_year">Jahreszahl</option>
            <option value="firework" data-i18n="anim_firework">Feuerwerk</option>
            <option value="countdown" data-i18n="anim_countdown">Countdown + Feuerwerk</option>
            <option value="sleigh" data-i18n="anim_sleigh">Rentierschlitten</option>
          </select>
        </div>
        <div class="field">
          <label for="sf-anim3">Animation 3</label>
          <select id="sf-anim3">
            <option value="" data-i18n="anim_none">Keine</option>
            <option value="date" data-i18n="anim_date">Datum</option>
            <option value="year" data-i18n="anim_year">Jahreszahl</option>
            <option value="firework" data-i18n="anim_firework">Feuerwerk</option>
            <option value="countdown" data-i18n="anim_countdown">Countdown + Feuerwerk</option>
            <option value="sleigh" data-i18n="anim_sleigh">Rentierschlitten</option>
          </select>
        </div>
        <p class="hint" data-i18n="anim_hint"></p>
        <p id="sf-countdown-hint" class="hint" data-i18n="countdown_hint"></p>
        <div class="form-actions">
          <button type="button" id="sf-save" class="primary-btn" data-i18n="save">Speichern</button>
          <button type="button" id="sf-test" class="text-btn" data-i18n="test">Testen</button>
          <button type="button" id="sf-cancel" class="text-btn" data-i18n="cancel">Abbrechen</button>
        </div>
      </div>
      <p id="show-result"></p>
    </div>
  </div>
  <script>
    var LAYOUTS = {
      de: {
        letters: ["I", "E", "S", "K", "I", "S", "T", "Q", "S", "I", "E", "B", "E", "N", "V", "I", "E", "R", "G", "E", "N", "A", "U", "S", "E", "C", "H", "S", "Z", "W", "E", "I", "N", "E", "D", "R", "E", "I", "F", "Ü", "N", "F", "+", "Z", "W", "Ö", "L", "F", "A", "C", "H", "T", "N", "E", "U", "N", "Z", "W", "A", "N", "Z", "I", "G", "Z", "E", "H", "N", "E", "L", "F", "V", "I", "E", "R", "T", "E", "L", "M", "I", "N", "U", "T", "E", "N", "N", "A", "C", "H", "I", "V", "O", "R", "V", "H", "A", "L", "B", "W", "N", "E", "U", "N", "S", "I", "E", "B", "E", "N", "Z", "E", "H", "N", "S", "E", "C", "H", "S", "Z", "W", "Ö", "L", "F", "D", "R", "E", "I", "F", "Ü", "N", "F", "V", "I", "E", "R", "A", "C", "H", "T", "K", "Z", "Z", "W", "E", "I", "N", "S", "E", "L", "F", "L", "F", "U", "H", "R", "V", "O", "R", "N", "A", "C", "H", "M", "I", "T", "T", "A", "G", "S", "M", "O", "R", "G", "E", "N", "S", "Q", "A", "B", "E", "N", "D", "S", "R", "W", "M", "I", "T", "T", "E", "R", "N", "A", "C", "H", "T", "S"],
        blocks: [-1, 0, 0, -1, 1, 1, 1, -1, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 6, 6, 7, 7, 8, 9, 10, 10, 10, 10, 11, 11, 11, 11, 12, 13, 13, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15, 16, 16, 16, 16, 16, 16, 16, 17, 17, 17, 17, 18, 18, 18, 19, 19, 19, 19, 19, 19, 19, 20, 20, 20, 20, 20, 20, 21, 22, 22, 22, 22, -1, 23, 23, 23, -1, 24, 24, 24, 24, -1, 25, 25, 25, 25, 26, 26, 26, 26, 26, 26, 27, 27, 27, 27, 28, 28, 28, 28, 28, 29, 29, 29, 29, 29, 30, 30, 30, 30, 31, 31, 31, 31, 32, 32, 32, 32, 33, 33, 33, 33, -1, -1, 34, 34, 35, 35, 36, -1, 37, 37, 37, -1, -1, 38, 38, 38, 39, 39, 39, 40, 40, 40, 40, 41, 41, 41, 41, 41, 41, 42, 43, 43, 43, 43, 43, 43, 43, -1, 44, 44, 44, 44, 44, 44, -1, -1, 45, 45, 45, 45, 45, 45, 46, 46, 46, 46, 46, 47]
      },
      zueri: {
        letters: ["Ä", "S", "K", "I", "S", "C", "H", "Q", "D", "R", "I", "D", "R", "Ü", "Z", "W", "E", "I", "N", "G'", "N", "A", "U", "S", "Ä", "C", "H", "S", "V", "I", "E", "R", "S", "I", "E", "B", "Ä", "Z", "W", "Ö", "L", "F", "F", "Ö", "I", "F", "Ä", "N", "A", "C", "H", "T", "N", "Ü", "Ü", "N", "Ä", "N", "Z", "W", "Ä", "N", "Z", "G", "Z", "Ä", "H", "E", "L", "F", "V", "I", "E", "R", "T", "E", "L", "M", "I", "N", "U", "T", "Ä", "W", "N", "A", "C", "H", "V", "O", "R", "A", "B", "H", "A", "L", "B", "I", "N", "Ü", "N", "I", "S", "I", "E", "B", "N", "I", "E", "L", "F", "I", "Z", "W", "E", "I", "S", "Z", "W", "Ö", "L", "F", "I", "D", "R", "Ü", "Y", "H", "F", "Ö", "I", "F", "I", "R", "A", "A", "C", "H", "T", "I", "V", "I", "E", "R", "I", "U", "R", "S", "Ä", "C", "H", "S", "I", "F", "Z", "Ä", "H", "N", "I", "D", "A", "M", "O", "M", "O", "R", "G", "Ä", "J", "N", "A", "M", "I", "T", "T", "A", "G", "A", "A", "B", "I", "G", "B", "Z'", "L", "M", "I", "T", "T", "E", "R", "N", "A", "C", "H", "T"],
        blocks: [0, 0, -1, 1, 1, 1, 1, -1, 2, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6, 7, 7, 7, 7, 8, 8, 8, 8, 9, 10, 10, 10, 10, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 13, 13, 13, 13, -1, -1, 14, 14, 14, 14, 15, 15, 15, 15, 16, -1, 17, 17, 17, 17, 17, 17, 18, 18, 18, 19, 19, 19, 20, 20, 20, 20, 20, 20, 20, 21, 21, 21, 21, 21, 21, -1, 22, 22, 22, 22, 23, 23, 23, 24, 24, 25, 25, 25, 25, 25, 26, 26, 26, 26, 27, 27, 27, 27, 27, 27, 28, 28, 28, 28, 29, 29, 30, 30, 31, 32, 32, 32, 32, 32, 32, 33, 33, 33, -1, -1, 34, 34, 34, 34, 34, -1, -1, 35, 35, 35, 35, 35, 36, 36, 36, 36, 36, -1, -1, 37, 37, 37, 37, 37, 37, -1, 38, 38, 38, 38, 38, -1, 39, 39, -1, 40, 40, 40, 40, 40, -1, 41, 41, 42, 42, 42, 42, 42, 42, 43, 43, 43, 43, 43, -1, 44, -1, 45, 45, 45, 45, 45, 45, 46, 46, 46, 46, 46]
      },
      en: {
        letters: ["I", "T", "J", "I", "S", "B", "E", "X", "A", "C", "T", "L", "Y", "P", "T", "W", "E", "N", "T", "Y", "S", "E", "V", "E", "N", "I", "N", "E", "H", "A", "L", "F", "I", "V", "E", "I", "G", "H", "T", "H", "I", "R", "F", "O", "U", "R", "T", "H", "R", "E", "E", "T", "W", "O", "N", "E", "S", "I", "X", "T", "E", "E", "N", "Q", "U", "A", "R", "T", "E", "R", "T", "W", "E", "L", "V", "E", "L", "E", "V", "E", "N", "T", "E", "N", "M", "I", "N", "U", "T", "E", "S", "L", "T", "O", "P", "A", "S", "T", "T", "W", "O", "T", "H", "R", "E", "E", "I", "G", "H", "T", "E", "N", "F", "I", "V", "E", "L", "E", "V", "E", "N", "S", "E", "V", "E", "N", "O", "N", "E", "S", "I", "X", "N", "I", "N", "E", "F", "O", "U", "R", "T", "W", "E", "L", "V", "E", "K", "O'", "C", "L", "O", "C", "K", "Z", "I", "N", "G", "T", "H", "E", "Z", "E", "V", "E", "N", "I", "N", "G", "A", "F", "T", "E", "R", "N", "O", "O", "N", "A", "T", "M", "I", "D", "N", "I", "G", "H", "T", "M", "O", "R", "N", "I", "N", "G", "J", "S"],
        blocks: [0, 0, -1, 1, 1, -1, 2, 2, 2, 2, 2, 2, 2, -1, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 5, 6, 6, 6, 7, 7, 7, 8, 9, 9, 10, 11, 11, 11, 12, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15, 15, 16, 16, 17, 18, 18, 19, 19, 19, 20, 20, 20, 20, 21, 21, 21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 23, 24, 24, 24, 24, 24, 25, 25, 25, 26, 26, 26, 26, 26, 26, 27, -1, 28, 28, 29, 29, 29, 29, 30, 30, 30, 31, 31, 31, 31, 32, 33, 33, 33, 34, 35, 35, 36, 36, 36, 37, 38, 38, 38, 38, 38, 39, 39, 39, 39, 39, 40, 40, 40, 41, 41, 41, 42, 42, 42, 42, 43, 43, 43, 43, 44, 44, 44, 44, 44, 44, -1, 45, 45, 45, 45, 45, 45, -1, 46, 46, -1, 47, 47, 47, -1, 48, 48, 48, 48, 48, 48, 48, 49, 49, 49, 49, 49, 50, 50, 50, 50, 51, 51, 52, 52, 52, 53, 53, 53, 53, 53, 54, 54, 54, 54, 54, 54, 54, -1, -1]
      }
    };
    var currentLang = null;

    // DE: Ist die Anmeldung abgelaufen, zurueck zur Login-Seite.
    // EN: If the session has expired, go back to the login page.
    var rawFetch = window.fetch.bind(window);
    window.fetch = function (url, options) {
      return rawFetch(url, options).then(function (r) {
        if (r.status === 401) location.reload();
        return r;
      });
    };

    var I18N = {
      de: {
        title_menu: 'Konfiguration', title_basic: 'Basiskonfiguration', title_display: 'Darstellung', title_ticker: 'Laufschrift',
        menu_basic_sub: 'WLAN und Zugangspasswort', menu_display_sub: 'Sprache, Farbe, Helligkeit, Sekunden', menu_ticker_sub: 'Geschwindigkeit, Dauer, Schrift',
        settings: 'Konfiguration', back: 'Zurück', ui_lang: 'Sprache der Oberfläche',
        wifi: 'WLAN', status_loading: 'Status wird geladen...', searching: 'Suche läuft...', rescan: 'Netzwerke neu suchen',
        password: 'Passwort', wifi_pw: 'WLAN-Passwort', save_connect: 'Speichern & verbinden', forget: 'WLAN-Zugangsdaten vergessen',
        access_pw: 'Zugangspasswort', new_pw: 'Neues Passwort', repeat_pw: 'Passwort wiederholen', save_pw: 'Passwort speichern',
        connected_to: 'Verbunden mit "{ssid}" ({ip})', own_ap: 'Eigenes WLAN aktiv: "{ssid}" ({ip})', status_error: 'Status konnte nicht geladen werden.',
        open_net: '(offen)', no_networks: 'Keine Netzwerke gefunden', scan_error: 'Fehler bei der Suche',
        choose_wifi: 'Bitte ein WLAN auswählen.', testing: 'Verbinde und teste... (bis zu 15s)',
        connected_ok: 'Verbunden! Erreichbar unter http://{host} oder http://{ip}. Der ESP startet jetzt neu...',
        connect_failed: 'Verbindung fehlgeschlagen (falsches Passwort oder WLAN nicht erreichbar). Der ESP startet neu und nutzt wieder das zuletzt funktionierende WLAN bzw. seinen eigenen Hotspot "ESP-WordClock".',
        restarting_wait: 'Der ESP startet gerade neu, bitte kurz warten.',
        confirm_forget: 'Gespeichertes WLAN wirklich vergessen? Der ESP startet danach neu und spannt seinen eigenen Hotspot "ESP-WordClock" auf. Das Zugangspasswort wird dabei auf den Standard zurückgesetzt.',
        deleting: 'Lösche WLAN-Daten...', forgotten: 'Erledigt. Der ESP startet neu und spannt den eigenen Hotspot "ESP-WordClock" auf.', restarting: 'Der ESP startet neu.',
        no_time: 'Zeit nicht verfügbar',
        pw_length: 'Das Passwort muss 4 bis 64 Zeichen lang sein.', pw_mismatch: 'Die beiden Passwörter stimmen nicht überein.',
        pw_saved: 'Gespeichert. Die Seite wird neu geladen, bitte mit dem neuen Passwort anmelden.', error: 'Fehler: ',
        clock_lang: 'Sprache der Wortuhr', accent: 'Akzentfarbe', brightness: 'Helligkeit der LEDs', night: 'Nachtmodus', night_on: 'Nachtmodus aktiv',
        from: 'Von', to: 'Bis', night_br: 'Helligkeit nachts', zero_off: '(0 = aus)',
        seconds_style: 'Sekunden-Anzeige', dimmed: 'Dazwischen abgedunkelt', smaller: 'Dazwischen verkleinert', complement: '5er-Schritte in Komplementärfarbe',
        speed: 'Geschwindigkeit', speed_hint: '(1 = langsam, 10 = schnell)', duration: 'Dauer der WLAN-Meldung',
        font: 'Schrift', font_large: 'Gross (5x7)', font_small: 'Klein (3x5)', ticker_test: 'Laufschrift testen',
        title_shows: 'Darstellungstexte', menu_shows_sub: 'Datum und Texte zu festen Zeiten',
        col_when: 'Wann', col_content: 'Inhalt', daily: 'Jeden Tag', weekday: 'Wochentag', monthly: '1x pro Monat', fixed_date: 'Datum',
        monthly_on: 'Monatlich am {day}.', day0: 'Sonntag', day1: 'Montag', day2: 'Dienstag', day3: 'Mittwoch', day4: 'Donnerstag', day5: 'Freitag', day6: 'Samstag',
        day_of_month: 'Tag im Monat', date_label: 'Datum (TT.MM. = jedes Jahr, TT.MM.JJJJ = einmalig)',
        start_time: 'Startzeit (hh:mm:ss)', interval: 'Wiederholen alle (hh:mm:ss, 00:00:00 = nie)', repeats: 'Anzahl Wiederholungen pro Tag (0 = unbegrenzt)',
        every_t: 'alle {time}', max_t: 'max. {n}x wiederholt', duration_s: 'Dauer der Anzeige (Sekunden)',
        anim_year: 'Jahreszahl', anim_sleigh: 'Rentierschlitten', anim_hint: 'Ablauf: Text, dann Animation 1, 2 und 3, danach von vorn, bis die Dauer abgelaufen ist. Datum 11 s, Jahreszahl 4 s, Feuerwerk 16 s, Rentierschlitten 4.5 s.',
        animation: 'Animation', anim_none: 'Keine', anim_date: 'Datum', line1: 'Text Zeile 1', line2: 'Text Zeile 2',
        anim_countdown: 'Countdown + Feuerwerk', anim_firework: 'Feuerwerk', new_year: 'Gutes Neues Jahr',
        countdown_hint: 'Der Countdown läuft immer zuerst und zählt bis zur nächsten vollen Minute (Startsekunde 0 = ab 60, 50 = ab 10). Danach folgen Text, Jahreszahl, Feuerwerk und weitere Animationen im Wechsel.',
        err_countdown: 'Die Dauer muss länger sein als der Countdown.',
        entry_title: 'Titel', new_year_title: 'Silvester', err_title: 'Bitte einen Titel eingeben.',
        priority_hint: 'Reihenfolge = Priorität: Überschneiden sich Anzeigen, gewinnt die obere.', move_up: 'Nach oben', move_down: 'Nach unten',
        new_entry: 'Neuer Eintrag', edit_entry: 'Eintrag bearbeiten', edit: 'Bearbeiten', test: 'Testen', del: 'Löschen', save: 'Speichern', cancel: 'Abbrechen',
        stop_show: 'Anzeige stoppen', no_entries: 'Noch keine Einträge.', confirm_delete: 'Diesen Eintrag wirklich löschen?',
        err_date: 'Datum bitte als TT.MM. oder TT.MM.JJJJ.', err_monthday: 'Tag im Monat: 1 bis 31.',
        err_start: 'Startzeit bitte als hh:mm:ss.', err_interval: 'Wiederholung bitte als hh:mm:ss (00:00:00 = nie).', err_repeats: 'Anzahl Wiederholungen: 0 bis 9999.', err_duration: 'Dauer: 1 bis 3600 Sekunden.',
        err_empty: 'Bitte eine Animation oder einen Text angeben.', err_full: 'Es sind höchstens 100 Einträge möglich.',
        err_load: 'Einträge konnten nicht geladen werden.', saved: 'Gespeichert.', test_running: 'Läuft auf der Uhr.'
      },
      en: {
        title_menu: 'Settings', title_basic: 'Basic setup', title_display: 'Appearance', title_ticker: 'Scrolling text',
        menu_basic_sub: 'WiFi and access password', menu_display_sub: 'Language, colour, brightness, seconds', menu_ticker_sub: 'Speed, duration, font',
        settings: 'Settings', back: 'Back', ui_lang: 'Interface language',
        wifi: 'WiFi', status_loading: 'Loading status...', searching: 'Scanning...', rescan: 'Scan again',
        password: 'Password', wifi_pw: 'WiFi password', save_connect: 'Save & connect', forget: 'Forget WiFi credentials',
        access_pw: 'Access password', new_pw: 'New password', repeat_pw: 'Repeat password', save_pw: 'Save password',
        connected_to: 'Connected to "{ssid}" ({ip})', own_ap: 'Own WiFi active: "{ssid}" ({ip})', status_error: 'Could not load the status.',
        open_net: '(open)', no_networks: 'No networks found', scan_error: 'Scan failed',
        choose_wifi: 'Please choose a WiFi network.', testing: 'Connecting and testing... (up to 15s)',
        connected_ok: 'Connected! Reachable at http://{host} or http://{ip}. The ESP is restarting...',
        connect_failed: 'Connection failed (wrong password or network out of reach). The ESP restarts and uses the last working WiFi or its own hotspot "ESP-WordClock".',
        restarting_wait: 'The ESP is restarting, please wait a moment.',
        confirm_forget: 'Really forget the saved WiFi? The ESP will restart and open its own hotspot "ESP-WordClock". The access password is reset to the default.',
        deleting: 'Deleting WiFi data...', forgotten: 'Done. The ESP restarts and opens its own hotspot "ESP-WordClock".', restarting: 'The ESP is restarting.',
        no_time: 'Time not available',
        pw_length: 'The password must be 4 to 64 characters long.', pw_mismatch: 'The two passwords do not match.',
        pw_saved: 'Saved. The page reloads, please log in with the new password.', error: 'Error: ',
        clock_lang: 'Word clock language', accent: 'Accent colour', brightness: 'LED brightness', night: 'Night mode', night_on: 'Night mode enabled',
        from: 'From', to: 'To', night_br: 'Night brightness', zero_off: '(0 = off)',
        seconds_style: 'Seconds display', dimmed: 'Dimmed in between', smaller: 'Smaller in between', complement: '5-second marks in complementary colour',
        speed: 'Speed', speed_hint: '(1 = slow, 10 = fast)', duration: 'Duration of the WiFi message',
        font: 'Font', font_large: 'Large (5x7)', font_small: 'Small (3x5)', ticker_test: 'Test scrolling text',
        title_shows: 'Display texts', menu_shows_sub: 'Date and texts at set times',
        col_when: 'When', col_content: 'Content', daily: 'Every day', weekday: 'Weekday', monthly: 'Once a month', fixed_date: 'Date',
        monthly_on: 'Monthly on day {day}', day0: 'Sunday', day1: 'Monday', day2: 'Tuesday', day3: 'Wednesday', day4: 'Thursday', day5: 'Friday', day6: 'Saturday',
        day_of_month: 'Day of month', date_label: 'Date (DD.MM. = every year, DD.MM.YYYY = once)',
        start_time: 'Start time (hh:mm:ss)', interval: 'Repeat every (hh:mm:ss, 00:00:00 = never)', repeats: 'Repeats per day (0 = no limit)',
        every_t: 'every {time}', max_t: 'repeated max. {n}x', duration_s: 'Display duration (seconds)',
        anim_year: 'Year', anim_sleigh: 'Reindeer sleigh', anim_hint: 'Sequence: text, then animation 1, 2 and 3, then from the start until the duration ends. Date 11 s, year 4 s, fireworks 16 s, reindeer sleigh 4.5 s.',
        animation: 'Animation', anim_none: 'None', anim_date: 'Date', line1: 'Text line 1', line2: 'Text line 2',
        anim_countdown: 'Countdown + fireworks', anim_firework: 'Fireworks', new_year: 'Happy New Year',
        countdown_hint: 'The countdown always runs first and counts to the next full minute (start second 0 = from 60, 50 = from 10). Then text, year, fireworks and further animations repeat.',
        err_countdown: 'The duration must be longer than the countdown.',
        entry_title: 'Title', new_year_title: "New Year's Eve", err_title: 'Please enter a title.',
        priority_hint: 'Order = priority: if displays overlap, the upper one wins.', move_up: 'Move up', move_down: 'Move down',
        new_entry: 'New entry', edit_entry: 'Edit entry', edit: 'Edit', test: 'Test', del: 'Delete', save: 'Save', cancel: 'Cancel',
        stop_show: 'Stop display', no_entries: 'No entries yet.', confirm_delete: 'Really delete this entry?',
        err_date: 'Please enter the date as DD.MM. or DD.MM.YYYY.', err_monthday: 'Day of month: 1 to 31.',
        err_start: 'Please enter the start time as hh:mm:ss.', err_interval: 'Please enter the repeat interval as hh:mm:ss (00:00:00 = never).', err_repeats: 'Repeats: 0 to 9999.', err_duration: 'Duration: 1 to 3600 seconds.',
        err_empty: 'Please choose an animation or enter a text.', err_full: 'At most 100 entries are possible.',
        err_load: 'Could not load the entries.', saved: 'Saved.', test_running: 'Running on the clock.'
      }
    };
    var uiLang = 'de';

    function t(key, values) {
      var text = I18N[uiLang][key] || key;
      Object.keys(values || {}).forEach(function (name) {
        text = text.split('{' + name + '}').join(values[name]);
      });
      return text;
    }

    var VIEWS = {
      '/': { id: 'view-home', title: null },
      '/config': { id: 'view-menu', title: 'title_menu' },
      '/config/basic': { id: 'view-basic', title: 'title_basic' },
      '/config/display': { id: 'view-display', title: 'title_display' },
      '/config/ticker': { id: 'view-ticker', title: 'title_ticker' },
      '/config/shows': { id: 'view-shows', title: 'title_shows' }
    };

    function currentView() {
      return VIEWS[location.pathname] || VIEWS['/'];
    }

    function updateTitle() {
      var view = currentView();
      document.getElementById('page-title').textContent = view.title ? t(view.title) : 'ESP-WordClock';
    }

    function render() {
      var view = currentView();
      var isHome = (view.id === 'view-home');
      Object.keys(VIEWS).forEach(function (path) {
        document.getElementById(VIEWS[path].id).classList.toggle('hidden', VIEWS[path] !== view);
      });
      updateTitle();
      document.getElementById('icon-gear').classList.toggle('hidden', !isHome);
      document.getElementById('ui-lang').classList.toggle('hidden', !isHome);
      document.getElementById('icon-back').classList.toggle('hidden', isHome);
      if (view.id === 'view-shows') {
        closeShowForm();
        document.getElementById('show-result').textContent = '';
        loadShows();
      }
      if (view.id === 'view-basic') {
        loadWifiStatus();
        scanNetworks();
      }
    }

    function go(path) {
      history.pushState({}, '', path);
      render();
    }

    document.getElementById('icon-gear').addEventListener('click', function () { go('/config'); });
    document.getElementById('icon-back').addEventListener('click', function () {
      go(location.pathname === '/config' ? '/' : '/config');
    });
    document.querySelectorAll('[data-go]').forEach(function (button) {
      button.addEventListener('click', function () { go(button.getAttribute('data-go')); });
    });
    window.addEventListener('popstate', render);

    function applyUiLanguage(lang) {
      uiLang = I18N[lang] ? lang : 'de';
      document.documentElement.lang = uiLang;
      document.getElementById('ui-lang').value = uiLang;
      document.querySelectorAll('[data-i18n]').forEach(function (el) {
        el.textContent = t(el.getAttribute('data-i18n'));
      });
      document.querySelectorAll('[data-i18n-placeholder]').forEach(function (el) {
        el.placeholder = t(el.getAttribute('data-i18n-placeholder'));
      });
      [['icon-gear', 'settings'], ['icon-back', 'back'], ['ui-lang', 'ui_lang']].forEach(function (pair) {
        var el = document.getElementById(pair[0]);
        el.setAttribute('aria-label', t(pair[1]));
        el.title = t(pair[1]);
      });
      updateTitle();
      if (clockBaseSeconds === null) syncClock();
    }

    function loadUiLanguage() {
      fetch('/api/ui-language').then(function (r) { return r.json(); }).then(function (data) {
        applyUiLanguage(data.language);
      }).catch(function () {});
    }

    document.getElementById('ui-lang').addEventListener('change', function () {
      applyUiLanguage(this.value);
      fetch('/api/ui-language', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: 'language=' + encodeURIComponent(this.value)
      }).catch(function () {});
    });

    function loadWifiStatus() {
      var el = document.getElementById('wifi-status');
      fetch('/wifi/status').then(function (r) { return r.json(); }).then(function (data) {
        if (data.mode === 'sta') {
          el.textContent = t('connected_to', { ssid: data.ssid, ip: data.ip });
        } else {
          el.textContent = t('own_ap', { ssid: data.ssid, ip: data.ip });
        }
      }).catch(function () {
        el.textContent = t('status_error');
      });
    }

    function scanNetworks() {
      var select = document.getElementById('ssid-select');
      select.innerHTML = '';
      select.add(new Option(t('searching'), ''));
      fetch('/scan').then(function (r) { return r.json(); }).then(function (list) {
        select.innerHTML = '';
        list.sort(function (a, b) { return b.rssi - a.rssi; });
        list.forEach(function (net) {
          var opt = document.createElement('option');
          opt.value = net.ssid;
          opt.textContent = net.ssid + (net.secure ? '' : ' ' + t('open_net'));
          select.appendChild(opt);
        });
        if (list.length === 0) {
          select.add(new Option(t('no_networks'), ''));
        }
      }).catch(function () {
        select.innerHTML = '';
        select.add(new Option(t('scan_error'), ''));
      });
    }

    document.getElementById('scan-btn').addEventListener('click', scanNetworks);

    document.getElementById('save-btn').addEventListener('click', function () {
      var ssid = document.getElementById('ssid-select').value;
      var password = document.getElementById('wifi-password').value;
      var resultEl = document.getElementById('save-result');
      if (!ssid) {
        resultEl.textContent = t('choose_wifi');
        return;
      }
      resultEl.textContent = t('testing');
      var body = 'ssid=' + encodeURIComponent(ssid) + '&password=' + encodeURIComponent(password);
      fetch('/wifi/save', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: body
      }).then(function (r) { return r.json(); }).then(function (data) {
        if (data.status === 'connected') {
          resultEl.textContent = t('connected_ok', { host: data.hostname, ip: data.ip });
        } else {
          resultEl.textContent = t('connect_failed');
        }
      }).catch(function () {
        resultEl.textContent = t('restarting_wait');
      });
    });

    document.getElementById('forget-btn').addEventListener('click', function () {
      if (!confirm(t('confirm_forget'))) {
        return;
      }
      var resultEl = document.getElementById('save-result');
      resultEl.textContent = t('deleting');
      fetch('/wifi/forget', { method: 'POST' }).then(function () {
        resultEl.textContent = t('forgotten');
      }).catch(function () {
        resultEl.textContent = t('restarting');
      });
    });

    var clockBaseSeconds = null;
    var clockBaseMs = null;

    function syncClock() {
      fetch('/api/time').then(function (r) { return r.json(); }).then(function (data) {
        if (data.synced) {
          clockBaseSeconds = data.seconds;
          clockBaseMs = Date.now();
        } else {
          clockBaseSeconds = null;
          document.getElementById('clock').textContent = t('no_time');
        }
      }).catch(function () {
        clockBaseSeconds = null;
        document.getElementById('clock').textContent = t('no_time');
      });
    }

    function updateSecondRing(ss) {
      document.querySelectorAll('.matrix-cell[data-second]').forEach(function (cell) {
        var sec = parseInt(cell.getAttribute('data-second'), 10);
        cell.classList.toggle('second-active', sec === ss);
      });
    }

    function tickClock() {
      if (clockBaseSeconds === null) {
        updateSecondRing(-1);
        return;
      }
      var elapsed = Math.floor((Date.now() - clockBaseMs) / 1000);
      var total = ((clockBaseSeconds + elapsed) % 86400 + 86400) % 86400;
      var hh = Math.floor(total / 3600);
      var mm = Math.floor((total % 3600) / 60);
      var ss = total % 60;
      var pad = function (n) { return (n < 10 ? '0' : '') + n; };
      document.getElementById('clock').textContent = pad(hh) + ':' + pad(mm) + ':' + pad(ss);
      updateSecondRing(ss);
      if (ss === 0) {
        syncMatrixState();
      }
    }

    function syncMatrixState() {
      fetch('/api/matrix-state').then(function (r) { return r.json(); }).then(function (data) {
        if (data.language !== currentLang) return;
        var activeSet = {};
        if (data.synced && data.active) {
          data.active.forEach(function (b) { activeSet[b] = true; });
        }
        document.querySelectorAll('.matrix-cell[data-block]').forEach(function (cell) {
          var block = parseInt(cell.getAttribute('data-block'), 10);
          cell.classList.toggle('active', !!activeSet[block]);
        });
      }).catch(function () {});
    }

    // DE: Wie auf der Uhr: Farbton um 180 Grad gedreht, bei Weiss und Grau Blau.
    // EN: Same as on the clock: hue turned by 180 degrees, blue for white and grey.
    function complementOf(color) {
      var rgb = [1, 3, 5].map(function (i) { return parseInt(color.substr(i, 2), 16); });
      var high = Math.max.apply(null, rgb);
      var low = Math.min.apply(null, rgb);
      if (high - low < 40) return '#0078ff';
      return '#' + rgb.map(function (v) { return ('0' + (high + low - v).toString(16)).slice(-2); }).join('');
    }

    function applyColor(color) {
      document.documentElement.style.setProperty('--active-color', color);
      document.documentElement.style.setProperty('--complement-color', complementOf(color));
      document.getElementById('accent-color').value = color;
    }

    function loadColor() {
      fetch('/api/color').then(function (r) { return r.json(); }).then(function (data) {
        if (data.color) {
          applyColor(data.color);
        }
      }).catch(function () {});
    }

    document.getElementById('accent-color').addEventListener('input', function () {
      applyColor(this.value);
    });

    document.getElementById('accent-color').addEventListener('change', function () {
      applyColor(this.value);
      var body = 'color=' + encodeURIComponent(this.value);
      fetch('/api/color', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: body
      }).catch(function () {});
    });

    function applyLanguage(lang) {
      if (!LAYOUTS[lang]) lang = 'de';
      currentLang = lang;
      var layout = LAYOUTS[lang];
      document.querySelectorAll('.letter-cell').forEach(function (cell, i) {
        cell.textContent = layout.letters[i];
        if (layout.blocks[i] >= 0) {
          cell.setAttribute('data-block', layout.blocks[i]);
        } else {
          cell.removeAttribute('data-block');
        }
        cell.classList.remove('active');
      });
      document.getElementById('language-select').value = lang;
    }

    function loadLanguage() {
      fetch('/api/language').then(function (r) { return r.json(); }).then(function (data) {
        applyLanguage(data.language);
        syncMatrixState();
      }).catch(function () {
        applyLanguage('de');
      });
    }

    document.getElementById('language-select').addEventListener('change', function () {
      var lang = this.value;
      applyLanguage(lang);
      fetch('/api/language', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: 'language=' + encodeURIComponent(lang)
      }).then(function () { syncMatrixState(); }).catch(function () {});
    });

    function applySecondStyle(style) {
      document.documentElement.classList.toggle('dim-mode-size', style === 'size');
      document.documentElement.classList.toggle('sec-complement', style === 'complement');
      document.getElementById('second-style-select').value = style;
    }

    function loadSecondStyle() {
      fetch('/api/second-style').then(function (r) { return r.json(); }).then(function (data) {
        if (data.style) {
          applySecondStyle(data.style);
        }
      }).catch(function () {});
    }

    document.getElementById('second-style-select').addEventListener('change', function () {
      applySecondStyle(this.value);
      var body = 'style=' + encodeURIComponent(this.value);
      fetch('/api/second-style', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: body
      }).catch(function () {});
    });

    var brightnessTimer = null;

    function applyBrightness(pct) {
      document.getElementById('brightness-range').value = pct;
      document.getElementById('brightness-value').textContent = pct;
    }

    function sendBrightness(pct, save) {
      fetch('/api/brightness', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: 'value=' + encodeURIComponent(pct) + '&save=' + (save ? '1' : '0')
      }).catch(function () {});
    }

    function loadBrightness() {
      fetch('/api/brightness').then(function (r) { return r.json(); }).then(function (data) {
        if (data.value) {
          applyBrightness(data.value);
        }
      }).catch(function () {});
    }

    // DE: Waehrend des Ziehens nur live anwenden (gedrosselt), beim Loslassen speichern.
    // EN: While dragging only apply live (throttled), save on release.
    document.getElementById('brightness-range').addEventListener('input', function () {
      var pct = this.value;
      applyBrightness(pct);
      if (brightnessTimer === null) {
        brightnessTimer = setTimeout(function () {
          brightnessTimer = null;
          sendBrightness(document.getElementById('brightness-range').value, false);
        }, 150);
      }
    });

    document.getElementById('brightness-range').addEventListener('change', function () {
      if (brightnessTimer !== null) {
        clearTimeout(brightnessTimer);
        brightnessTimer = null;
      }
      sendBrightness(this.value, true);
    });

    function loadNight() {
      fetch('/api/night').then(function (r) { return r.json(); }).then(function (data) {
        document.getElementById('night-enabled').checked = !!data.enabled;
        document.getElementById('night-from').value = data.from;
        document.getElementById('night-to').value = data.to;
        document.getElementById('night-brightness').value = data.brightness;
        document.getElementById('night-brightness-value').textContent = data.brightness;
      }).catch(function () {});
    }

    function saveNight() {
      var from = document.getElementById('night-from').value;
      var to = document.getElementById('night-to').value;
      if (!from || !to) return;
      var body = 'enabled=' + (document.getElementById('night-enabled').checked ? '1' : '0') +
        '&from=' + encodeURIComponent(from) +
        '&to=' + encodeURIComponent(to) +
        '&brightness=' + encodeURIComponent(document.getElementById('night-brightness').value);
      fetch('/api/night', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: body
      }).catch(function () {});
    }

    ['night-enabled', 'night-from', 'night-to', 'night-brightness'].forEach(function (id) {
      document.getElementById(id).addEventListener('change', saveNight);
    });
    document.getElementById('night-brightness').addEventListener('input', function () {
      document.getElementById('night-brightness-value').textContent = this.value;
    });

    function loadMsg() {
      fetch('/api/message-settings').then(function (r) { return r.json(); }).then(function (data) {
        document.getElementById('scroll-range').value = data.speed;
        document.getElementById('scroll-value').textContent = data.speed;
        document.getElementById('msg-duration').value = data.duration;
        document.getElementById('msg-duration-value').textContent = data.duration;
        document.getElementById('msg-font').value = data.font;
      }).catch(function () {});
    }

    function saveMsg() {
      var body = 'speed=' + encodeURIComponent(document.getElementById('scroll-range').value) +
        '&duration=' + encodeURIComponent(document.getElementById('msg-duration').value) +
        '&font=' + encodeURIComponent(document.getElementById('msg-font').value);
      fetch('/api/message-settings', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: body
      }).catch(function () {});
    }

    ['scroll-range', 'msg-duration', 'msg-font'].forEach(function (id) {
      document.getElementById(id).addEventListener('change', saveMsg);
    });
    document.getElementById('scroll-range').addEventListener('input', function () {
      document.getElementById('scroll-value').textContent = this.value;
    });
    document.getElementById('msg-duration').addEventListener('input', function () {
      document.getElementById('msg-duration-value').textContent = this.value;
    });

    document.getElementById('scroll-test-btn').addEventListener('click', function () {
      fetch('/api/message-test', { method: 'POST' }).catch(function () {});
    });

    document.getElementById('admin-password-btn').addEventListener('click', function () {
      var pw = document.getElementById('admin-password').value;
      var pw2 = document.getElementById('admin-password2').value;
      var resultEl = document.getElementById('admin-password-result');
      if (pw.length < 4 || pw.length > 64) {
        resultEl.textContent = t('pw_length');
        return;
      }
      if (pw !== pw2) {
        resultEl.textContent = t('pw_mismatch');
        return;
      }
      fetch('/api/password', {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: 'password=' + encodeURIComponent(pw)
      }).then(function (r) {
        if (!r.ok) return r.text().then(function (t) { throw new Error(t); });
        document.getElementById('admin-password').value = '';
        document.getElementById('admin-password2').value = '';
        resultEl.textContent = t('pw_saved');
        setTimeout(function () { location.reload(); }, 2000);
      }).catch(function (e) {
        resultEl.textContent = t('error') + e.message;
      });
    });

    // DE: Darstellungstexte. Ein Eintrag ist eine Liste: Art, Wert, Startzeit, Intervall,
    //     Wiederholungen, Dauer, Animation 1-3, Textzeile 1, Textzeile 2, Titel (wie auf der Uhr).
    // EN: Display texts. An entry is a list: type, value, start time, interval, repeats,
    //     duration, animation 1-3, text line 1, text line 2, title (same order as on the clock).
    var shows = [];
    var editIndex = -1;

    function byId(id) { return document.getElementById(id); }

    function post(url, name, value) {
      return fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: name + '=' + encodeURIComponent(value)
      }).then(function (r) {
        if (!r.ok) return r.text().then(function (text) { throw new Error(text); });
      });
    }

    function showMessage(text) { byId('show-result').textContent = text; }
    function showError(e) { showMessage(t('error') + e.message); }

    function twoDigits(v) { return ('0' + v).slice(-2); }

    function whenText(s) {
      if (s[0] === 'W') return t('day' + s[1]);
      if (s[0] === 'M') return t('monthly_on', { day: s[1] });
      if (s[0] === 'F') return s[1];
      return t('daily');
    }

    function contentText(s) {
      var parts = [];
      var text = (s[9] + ' ' + s[10]).trim();
      if (text) parts.push('"' + text + '"');
      [s[6], s[7], s[8]].forEach(function (animation) {
        if (animation) parts.push(t('anim_' + animation));
      });
      return parts.join(' + ');
    }

    function timeTexts(s) {
      var lines = [s[2]];
      if (s[3] !== '00:00:00') {
        lines.push(t('every_t', { time: s[3] }) + (s[4] !== '0' ? ', ' + t('max_t', { n: s[4] }) : ''));
      }
      return lines;
    }

    function addCell(row, main, details) {
      var cell = row.insertCell();
      cell.textContent = main;
      details.forEach(function (detail) {
        var small = document.createElement('small');
        small.textContent = detail;
        cell.appendChild(small);
      });
    }

    function addAction(cell, label, action) {
      var button = document.createElement('button');
      button.type = 'button';
      button.className = 'text-btn';
      button.textContent = label;
      button.addEventListener('click', action);
      cell.appendChild(button);
    }

    function addArrows(cell, index) {
      var box = document.createElement('div');
      box.className = 'order';
      [['\u25B2', -1, 'move_up'], ['\u25BC', 1, 'move_down']].forEach(function (arrow) {
        var button = document.createElement('button');
        button.type = 'button';
        button.textContent = arrow[0];
        button.title = t(arrow[2]);
        button.setAttribute('aria-label', t(arrow[2]));
        button.disabled = index + arrow[1] < 0 || index + arrow[1] >= shows.length;
        button.addEventListener('click', function () { moveShow(index, arrow[1]); });
        box.appendChild(button);
      });
      cell.appendChild(box);
    }

    var moving = false;  // verhindert Doppelklicks waehrend des Speicherns / no double clicks while saving

    function moveShow(index, step) {
      if (moving) return;
      moving = true;
      var list = shows.slice();
      list[index] = shows[index + step];
      list[index + step] = shows[index];
      saveShows(list).then(function () { moving = false; });
    }

    function renderShows() {
      var body = byId('show-rows');
      body.textContent = '';
      shows.forEach(function (s, i) {
        var row = body.insertRow();
        if (s[11]) addCell(row, s[11], [whenText(s)].concat(timeTexts(s)));
        else addCell(row, whenText(s), timeTexts(s));
        addCell(row, contentText(s), [s[5] + ' s']);
        var actions = row.insertCell();
        addArrows(actions, i);
        addAction(actions, t('edit'), function () { openShowForm(i); });
        addAction(actions, t('test'), function () { testShow(s); });
        addAction(actions, t('del'), function () {
          if (!confirm(t('confirm_delete'))) return;
          closeShowForm();
          saveShows(shows.filter(function (_, j) { return j !== i; }));
        });
      });
      byId('show-empty').classList.toggle('hidden', shows.length > 0);
    }

    function loadShows() {
      fetch('/api/shows').then(function (r) {
        if (!r.ok) throw new Error(r.status);
        return r.text();
      }).then(function (text) {
        shows = text.split('\n').filter(Boolean).map(function (line) { return line.split('\t'); });
        renderShows();
      }).catch(function () { showMessage(t('err_load')); });
    }

    function saveShows(list) {
      var data = list.map(function (s) { return s.join('\t'); }).join('\n');
      return post('/api/shows', 'data', data).then(function () {
        shows = list;
        renderShows();
        closeShowForm();
        showMessage(t('saved'));
      }).catch(showError);
    }

    function testShow(s) {
      post('/api/shows/test', 'entry', s.join('\t')).then(function () {
        showMessage(t('test_running'));
      }).catch(showError);
    }

    var ANIMATION_FIELDS = ['sf-anim1', 'sf-anim2', 'sf-anim3'];

    function hasCountdown() {
      return ANIMATION_FIELDS.some(function (id) { return byId(id).value === 'countdown'; });
    }

    function updateShowFields() {
      var type = byId('sf-type').value;
      byId('sf-weekday-field').classList.toggle('hidden', type !== 'W');
      byId('sf-monthday-field').classList.toggle('hidden', type !== 'M');
      byId('sf-date-field').classList.toggle('hidden', type !== 'F');
      byId('sf-countdown-hint').classList.toggle('hidden', !hasCountdown());
    }

    // DE: Waehlt man in einem neuen Eintrag den Countdown, wird Silvester vorausgefuellt.
    // EN: Choosing the countdown in a new entry pre-fills New Year's Eve.
    function prefillNewYear() {
      if (editIndex >= 0 || !hasCountdown() || byId('sf-type').value !== 'D') return;
      byId('sf-type').value = 'F';
      byId('sf-date').value = '31.12.';
      byId('sf-start').value = '23:59:00';
      byId('sf-interval').value = '00:00:00';
      if (byId('sf-duration').value === '11') byId('sf-duration').value = '180';
      if (!byId('sf-line1').value && !byId('sf-line2').value) byId('sf-line1').value = t('new_year');
      if (!byId('sf-title').value) byId('sf-title').value = t('new_year_title');
    }

    // Reihenfolge der Felder 2-10 im Eintrag / order of the entry fields 2-10
    var ENTRY_FIELDS = ['sf-start', 'sf-interval', 'sf-repeats', 'sf-duration'].concat(ANIMATION_FIELDS, ['sf-line1', 'sf-line2']);

    function openShowForm(index) {
      editIndex = index;
      var s = index < 0 ? ['D', '', '00:00:00', '00:01:00', '0', '11', 'date', '', '', '', '', ''] : shows[index];
      byId('show-form-title').textContent = t(index < 0 ? 'new_entry' : 'edit_entry');
      byId('sf-title').value = s[11] || '';
      byId('sf-type').value = s[0];
      byId('sf-weekday').value = s[0] === 'W' ? s[1] : '1';
      byId('sf-monthday').value = s[0] === 'M' ? s[1] : '1';
      byId('sf-date').value = s[0] === 'F' ? s[1] : '';
      ENTRY_FIELDS.forEach(function (id, i) {
        byId(id).value = s[i + 2];
      });
      updateShowFields();
      showMessage('');
      byId('show-form').classList.remove('hidden');
      byId('show-form').scrollIntoView();
    }

    function closeShowForm() {
      byId('show-form').classList.add('hidden');
    }

    // DE: Liest das Formular; bei einem Fehler wird er angezeigt und null geliefert.
    // EN: Reads the form; on an error it is shown and null is returned.
    function readShowForm() {
      function fail(key) { showMessage(t(key)); return null; }
      function number(id, low, high, mayBeEmpty) {
        var input = byId(id);
        if (input.value === '') return (mayBeEmpty && !input.validity.badInput) ? '' : null;
        var n = Number(input.value);
        return (Number.isInteger(n) && n >= low && n <= high) ? String(n) : null;
      }
      var type = byId('sf-type').value;
      var value = '';
      if (type === 'W') value = byId('sf-weekday').value;
      if (type === 'M') {
        value = number('sf-monthday', 1, 31, false);
        if (value === null) return fail('err_monthday');
      }
      if (type === 'F') {
        value = byId('sf-date').value.trim();
        var parts = value.match(/^(\d{1,2})\.(\d{1,2})(\.(20\d\d)?)?$/);
        if (!parts || +parts[1] < 1 || +parts[1] > 31 || +parts[2] < 1 || +parts[2] > 12) return fail('err_date');
      }
      function clock(id, fallback) {
        var parts = (byId(id).value.trim() || fallback).match(/^(\d{1,2}):(\d{2}):(\d{2})$/);
        if (!parts || +parts[1] > 23 || +parts[2] > 59 || +parts[3] > 59) return null;
        return twoDigits(parts[1]) + ':' + parts[2] + ':' + parts[3];
      }
      var start = clock('sf-start', '');
      if (start === null) return fail('err_start');
      var interval = clock('sf-interval', '00:00:00');
      if (interval === null) return fail('err_interval');
      var repeats = number('sf-repeats', 0, 9999, true);
      if (repeats === null) return fail('err_repeats');
      var duration = number('sf-duration', 1, 3600, false);
      if (duration === null) return fail('err_duration');
      var animations = ANIMATION_FIELDS.map(function (id) { return byId(id).value; });
      var line1 = byId('sf-line1').value.replace(/[\t\r\n]/g, ' ').trim();
      var line2 = byId('sf-line2').value.replace(/[\t\r\n]/g, ' ').trim();
      if (!animations.join('') && !line1 && !line2) return fail('err_empty');
      if (hasCountdown() && Number(duration) <= 60 - Number(start.slice(6))) return fail('err_countdown');
      var title = byId('sf-title').value.replace(/[\t\r\n]/g, ' ').trim();
      return [type, value, start, interval, repeats || '0', duration].concat(animations, [line1, line2, title]);
    }

    byId('sf-type').addEventListener('change', updateShowFields);
    ANIMATION_FIELDS.forEach(function (id) {
      byId(id).addEventListener('change', function () {
        prefillNewYear();
        updateShowFields();
      });
    });
    byId('show-add').addEventListener('click', function () {
      if (shows.length >= 100) { showMessage(t('err_full')); return; }
      openShowForm(-1);
    });
    byId('show-stop').addEventListener('click', function () {
      post('/api/shows/stop', 'stop', '1').then(function () { showMessage(''); }).catch(showError);
    });
    byId('sf-cancel').addEventListener('click', function () {
      closeShowForm();
      showMessage('');
    });
    byId('sf-test').addEventListener('click', function () {
      var s = readShowForm();
      if (s) testShow(s);
    });
    byId('sf-save').addEventListener('click', function () {
      var s = readShowForm();
      if (!s) return;
      if (!s[11]) { showMessage(t('err_title')); return; }
      var list = shows.slice();
      if (editIndex < 0) list.push(s);
      else list[editIndex] = s;
      saveShows(list);
    });

    // DE: Laufschrift und Darstellungen der Uhr spiegeln: Solange eine laeuft, liefert die Uhr
    //     die Farben aller 256 Felder, zeilenweise von oben links.
    // EN: Mirror ticker and displays of the clock: while one is running, the clock delivers
    //     the colours of all 256 cells, row by row from the top left.
    var frameShown = false;

    function showFrame(frame) {
      var active = frame.length === 256 * 6;
      if (!active && !frameShown) return;
      frameShown = active;
      var matrix = document.querySelector('.matrix');
      matrix.classList.toggle('showing', active);
      matrix.querySelectorAll('.matrix-cell').forEach(function (cell, i) {
        var color = active ? frame.substr(i * 6, 6) : '';
        // Fast schwarze Werte gelten als aus / nearly black counts as off
        var lit = active && [0, 2, 4].some(function (p) { return parseInt(color.substr(p, 2), 16) >= 40; });
        var value = lit ? '#' + color : '';
        cell.classList.toggle('lit', lit);
        var dot = cell.querySelector('.dot');
        if (dot) dot.style.setProperty('background', value, value ? 'important' : '');
        else cell.style.color = value;
      });
    }

    function pollFrame() {
      if (currentView().id !== 'view-home' || document.hidden) {
        setTimeout(pollFrame, 500);
        return;
      }
      fetch('/api/frame').then(function (r) { return r.ok ? r.text() : ''; }).then(function (text) {
        showFrame(text);
        setTimeout(pollFrame, frameShown ? 80 : 1000);
      }).catch(function () {
        showFrame('');
        setTimeout(pollFrame, 3000);
      });
    }

    pollFrame();
    setInterval(tickClock, 1000);
    setInterval(syncClock, 60000);
    setInterval(syncMatrixState, 60000);
    syncClock();
    loadLanguage();
    loadColor();
    loadSecondStyle();
    loadBrightness();
    loadNight();
    loadMsg();
    loadUiLanguage();

    render();
  </script>
</body>
</html>
)WCPAGE";

String jsonEscape(const String &s) {
  String out;
  out.reserve(s.length() + 4);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') {
      out += '\\';
    }
    out += c;
  }
  return out;
}

void handleRoot() {
  // DE: send_P sendet direkt aus dem Flash. send() wuerde die grosse Seite zuerst ins RAM
  //     kopieren und bei Speichermangel eine leere (weisse) Seite liefern.
  // EN: send_P streams straight from flash. send() would first copy the large page to RAM
  //     and deliver an empty (white) page if memory is short.
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleScan() {
  int n = WiFi.scanNetworks();
  String json = "[";
  for (int i = 0; i < n; i++) {
    if (i > 0) json += ",";
    json += "{\"ssid\":\"" + jsonEscape(WiFi.SSID(i)) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"secure\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true") + "}";
  }
  json += "]";
  WiFi.scanDelete();
  server.send(200, "application/json", json);
}

void handleWifiStatus() {
  String json = "{";
  if (staConnected) {
    json += "\"mode\":\"sta\",\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  } else {
    json += "\"mode\":\"ap\",\"ssid\":\"" + String(AP_SSID) + "\",\"ip\":\"" + WiFi.softAPIP().toString() + "\"";
  }
  json += "}";
  server.send(200, "application/json", json);
}

void handleWifiSave() {
  if (!server.hasArg("ssid") || server.arg("ssid").isEmpty()) {
    server.send(400, "text/plain", "SSID fehlt.");
    return;
  }
  String ssid = server.arg("ssid");
  String password = server.arg("password");

  // DE: Live-Test der Verbindung. Der eigene AP bleibt aktiv, damit die
  //     Verbindung zur Konfigurationsseite nicht abbricht.
  // EN: Live test of the connection. The own AP stays active so that the
  //     connection to the configuration page is not lost.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);
  WiFi.begin(ssid.c_str(), password.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < STA_CONNECT_TIMEOUT_MS) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    IPAddress ip = WiFi.localIP();

    // DE: Nur bei bestaetigtem Erfolg dauerhaft speichern.
    // EN: Store permanently only after a confirmed success.
    prefs.begin("wordclock", false);
    prefs.putString("ssid", ssid);
    prefs.putString("password", password);
    prefs.end();

    server.send(200, "application/json",
      "{\"status\":\"connected\",\"ip\":\"" + ip.toString() + "\",\"hostname\":\"" + String(MDNS_HOSTNAME) + ".local\"}");
    delay(800);
    ESP.restart();
  } else {
    // DE: Nicht gespeichert. Der Neustart faellt auf das zuletzt funktionierende
    //     WLAN bzw. den eigenen AP zurueck.
    // EN: Not stored. The restart falls back to the last working WiFi
    //     or to the own access point.
    server.send(200, "application/json",
      "{\"status\":\"failed\",\"hostname\":\"" + String(MDNS_HOSTNAME) + ".local\"}");
    delay(800);
    ESP.restart();
  }
}

void handleColorGet() {
  server.send(200, "application/json", "{\"color\":\"" + accentColor + "\"}");
}

void handleColorSave() {
  if (!server.hasArg("color")) {
    server.send(400, "text/plain", "Farbe fehlt.");
    return;
  }
  String color = server.arg("color");
  // DE: Einfache Validierung: erwartetes Format #rrggbb (7 Zeichen).
  // EN: Simple validation: expected format #rrggbb (7 characters).
  bool valid = color.length() == 7 && color[0] == '#';
  for (size_t i = 1; valid && i < color.length(); i++) {
    char c = color[i];
    bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    if (!isHex) valid = false;
  }
  if (!valid) {
    server.send(400, "text/plain", "Ungueltiges Farbformat.");
    return;
  }

  accentColor = color;
  ledDirty = true;
  prefs.begin("wordclock", false);
  prefs.putString("color", accentColor);
  prefs.end();

  server.send(200, "application/json", "{\"status\":\"saved\",\"color\":\"" + accentColor + "\"}");
}

static uint8_t brightnessFromPct(uint8_t pct) {
  int v = (pct * 255 + 50) / 100;
  return (uint8_t)(v < 1 ? 1 : v);
}

void handleBrightnessGet() {
  server.send(200, "application/json", "{\"value\":" + String(brightnessPct) + "}");
}

void handleBrightnessSave() {
  if (!server.hasArg("value")) {
    server.send(400, "text/plain", "Wert fehlt.");
    return;
  }
  int pct = server.arg("value").toInt();
  if (pct < 1 || pct > 100) {
    server.send(400, "text/plain", "Ungueltiger Wert.");
    return;
  }

  brightnessPct = (uint8_t)pct;
  pixels.setBrightness(brightnessFromPct(brightnessPct));
  ledDirty = true;
  if (server.arg("save") == "1") {
    prefs.begin("wordclock", false);
    prefs.putUChar("bright", brightnessPct);
    prefs.end();
  }

  server.send(200, "application/json", "{\"status\":\"ok\",\"value\":" + String(brightnessPct) + "}");
}

static String minutesToHHMM(uint16_t mins) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d:%02d", mins / 60, mins % 60);
  return String(buf);
}

static bool parseHHMM(const String &s, uint16_t &mins) {
  if (s.length() != 5 || s[2] != ':') return false;
  if (!isDigit(s[0]) || !isDigit(s[1]) || !isDigit(s[3]) || !isDigit(s[4])) return false;
  int h = s.substring(0, 2).toInt();
  int m = s.substring(3, 5).toInt();
  if (h > 23 || m > 59) return false;
  mins = (uint16_t)(h * 60 + m);
  return true;
}

void handleNightGet() {
  String json = String("{\"enabled\":") + (nightEnabled ? "true" : "false") +
                ",\"from\":\"" + minutesToHHMM(nightFromMin) +
                "\",\"to\":\"" + minutesToHHMM(nightToMin) +
                "\",\"brightness\":" + String(nightBrightnessPct) + "}";
  server.send(200, "application/json", json);
}

void handleNightSave() {
  uint16_t from, to;
  int br = server.arg("brightness").toInt();
  if (!server.hasArg("enabled") || !server.hasArg("brightness") || br < 0 || br > 100 ||
      !parseHHMM(server.arg("from"), from) || !parseHHMM(server.arg("to"), to)) {
    server.send(400, "text/plain", "Ungueltige Werte.");
    return;
  }

  nightEnabled = server.arg("enabled") == "1";
  nightFromMin = from;
  nightToMin = to;
  nightBrightnessPct = (uint8_t)br;
  ledDirty = true;
  prefs.begin("wordclock", false);
  prefs.putBool("nightOn", nightEnabled);
  prefs.putUShort("nightFrom", nightFromMin);
  prefs.putUShort("nightTo", nightToMin);
  prefs.putUChar("nightBr", nightBrightnessPct);
  prefs.end();

  server.send(200, "application/json", "{\"status\":\"saved\"}");
}

void handleSecondStyleGet() {
  server.send(200, "application/json", "{\"style\":\"" + secondStyle + "\"}");
}

void handleSecondStyleSave() {
  if (!server.hasArg("style")) {
    server.send(400, "text/plain", "Stil fehlt.");
    return;
  }
  String style = server.arg("style");
  if (style != "opacity" && style != "size" && style != "complement") {
    server.send(400, "text/plain", "Ungueltiger Stil.");
    return;
  }

  secondStyle = style;
  prefs.begin("wordclock", false);
  prefs.putString("secondstyle", secondStyle);
  prefs.end();

  server.send(200, "application/json", "{\"status\":\"saved\",\"style\":\"" + secondStyle + "\"}");
}

void handleLanguageGet() {
  server.send(200, "application/json", "{\"language\":\"" + language + "\"}");
}

void handleLanguageSave() {
  if (!server.hasArg("language")) {
    server.send(400, "text/plain", "Sprache fehlt.");
    return;
  }
  String lang = server.arg("language");
  if (lang != "de" && lang != "zueri" && lang != "en") {
    server.send(400, "text/plain", "Ungueltige Sprache.");
    return;
  }

  language = lang;
  ledDirty = true;
  prefs.begin("wordclock", false);
  prefs.putString("lang", language);
  prefs.end();

  server.send(200, "application/json", "{\"status\":\"saved\",\"language\":\"" + language + "\"}");
}

bool getLocalHourMinute(int &h, int &m) {
  time_t nowUtc;
  time(&nowUtc);
  if (nowUtc < 1700000000) {
    return false;
  }
  struct tm timeinfo;
  localtime_r(&nowUtc, &timeinfo);
  h = timeinfo.tm_hour;
  m = timeinfo.tm_min;
  return true;
}

void handleTime() {
  time_t nowUtc;
  time(&nowUtc);

  if (nowUtc < 1700000000) {
    server.send(200, "application/json", "{\"synced\":false}");
    return;
  }

  struct tm timeinfo;
  localtime_r(&nowUtc, &timeinfo);
  char buf[9];
  strftime(buf, sizeof(buf), "%H:%M:%S", &timeinfo);
  long secondsSinceMidnight = timeinfo.tm_hour * 3600L + timeinfo.tm_min * 60L + timeinfo.tm_sec;

  server.send(200, "application/json",
    "{\"synced\":true,\"seconds\":" + String(secondsSinceMidnight) + ",\"time\":\"" + String(buf) + "\"}");
}

// DE: Entscheidet fuer einen Buchstaben-Block (data-block="N" im Webinterface), ob er
//     bei Stunde h (0-23) und Minute m (0-59) leuchtet. Bedingungen aus einer
//     Excel-Tabelle (ODER=OR, UND=AND, NICHT=NOT, $V$1=Minute, $U$1=Stunde).
// EN: Decides for one letter block (data-block="N" in the web interface) whether it is
//     lit at hour h (0-23) and minute m (0-59). Conditions come from a spreadsheet
//     (ODER=OR, UND=AND, NICHT=NOT, $V$1=minute, $U$1=hour).
bool isBlockActiveDe(int block, int h, int m) {
  switch (block) {
    case 0: return true;                                                          // ES
    case 1: return true;                                                          // IST
    case 2: return (m==7||m==53||m==17||m==43);                                   // SIEBEN
    case 3: return (m==4||m==14||m==26||m==46||m==34||m==56||m==24||m==36);       // VIER
    case 4: return (m==0||m==30||m==15||m==45||m==20||m==40);                     // GENAU
    case 5: return (m==6||m==54||m==16||m==44);                                   // SECHS
    case 6: return (m==2||m==28||m==32||m==58||m==22||m==38);                     // ZW
    case 7: return (m==2||m==28||m==32||m==58||m==1||m==29||m==31||m==59||m==15||m==45||m==21||m==39||m==22||m==38); // EI
    case 8: return (m==1||m==29||m==31||m==59||m==15||m==45||m==21||m==39);       // N (Kontext / context ZWEI)
    case 9: return (m==1||m==29||m==31||m==59);                                   // E
    case 10: return (m==3||m==27||m==33||m==57||m==13||m==47||m==23||m==37);      // DREI
    case 11: return (m==5||m==25||m==35||m==55);                                  // FUENF
    case 12: return ((m>=21&&m<25)||(m>35&&m<=39));                               // +
    case 13: return (m==12||m==48);                                               // ZWOELF
    case 14: return (m==8||m==52||m==18||m==42);                                  // ACHT
    case 15: return (m==9||m==51||m==19||m==41);                                  // NEUN
    case 16: return ((m>=20&&m<25)||(m>35&&m<=40));                               // ZWANZIG
    case 17: return (m==10||m==50||(m>=13&&m<=19&&m!=15)||(m>=41&&m<=47&&m!=45)); // ZEHN
    case 18: return (m==11||m==49);                                               // ELF
    case 19: return (m==15||m==45);                                               // VIERTEL
    case 20: return !(m==0||m==15||m==30||m==45);                                 // MINUTE
    case 21: return !(m==0||m==15||m==30||m==45||m==1||m==29||m==31||m==59);      // N (MINUTEN / minutes)
    case 22: return ((m>=1&&m<=24)||(m>=31&&m<36));                               // NACH
    case 23: return ((m>24&&m<=29)||(m>=36&&m<=59));                              // VOR
    case 24: return (m>=25&&m<=35);                                               // HALB
    case 25: return ((m>=25&&(h==8||h==20))||(m<25&&(h==9||h==21)));              // NEUN (Stunde / hour)
    case 26: return ((m>=25&&(h==6||h==18))||(m<25&&(h==7||h==19)));              // SIEBEN (Stunde / hour)
    case 27: return ((m>=25&&(h==9||h==21))||(m<25&&(h==10||h==22)));             // ZEHN (Stunde / hour)
    case 28: return ((m>=25&&(h==5||h==17))||(m<25&&(h==6||h==18)));              // SECHS (Stunde / hour)
    case 29: return (m>=25&&(h==11||h==23)&&m<=35);                               // ZWOELF (Stunde / hour)
    case 30: return ((m>=25&&(h==2||h==14))||(m<25&&(h==3||h==15)));              // DREI (Stunde / hour)
    case 31: return ((m>=25&&(h==4||h==16))||(m<25&&(h==5||h==17)));              // FUENF (Stunde / hour)
    case 32: return ((m>=25&&(h==3||h==15))||(m<25&&(h==4||h==16)));              // VIER (Stunde / hour)
    case 33: return ((m>=25&&(h==7||h==19))||(m<25&&(h==8||h==20)));              // ACHT (Stunde / hour)
    case 34: return ((m>=25&&(h==1||h==13))||(m<25&&(h==2||h==14)));              // ZW (Stunde / hour)
    case 35: return ((m>=25&&(h==1||h==13))||(m<25&&(h==2||h==14))||(m>=25&&(h==12||h==0))||(m<=25&&(h==1||h==13))); // EI (Stunde / hour)
    case 36: return ((m>=25&&(h==12||h==0))||(m<25&&(h==1||h==13)));              // N (Kontext / context EIN)
    case 37: return ((m>=25&&(h==10||h==22))||(m<25&&(h==11||h==23)));            // ELF (Stunde / hour)
    case 38: return !(((h==11||h==23)&&m>35)||((h==12||h==0)&&m<25));             // UHR
    case 39: return (h>=9&&h<11);                                                 // VOR
    case 40: return (h>12&&h<18);                                                 // NACH
    case 41: return ((h>12&&h<18)||(h>=11&&h<13)||(h>=9&&h<11));                  // MITTAG
    case 42: return ((h>12&&h<18)||(h==11&&m<=35)||(h==12&&m>=25)||(h>=9&&h<11)); // S (MITTAGS)
    case 43: return (h>=6&&h<9);                                                  // MORGENS
    case 44: return (h>=18&&h<22);                                                // ABENDS
    case 45: return ((h>=23&&m>35)||(h<1&&m<25));                                 // MITTER
    case 46: return (h>=22||h<6);                                                 // NACHT
    case 47: return ((h>=22||h<6) && !((h>=23&&m>35)||(h<1&&m<25)));              // S (MITTERNACHTS)
    default: return false;
  }
}

// DE: Zueri-Duetsch (Zuercher Dialekt): gleiche Konvention wie oben.
// EN: Zurich German dialect: same convention as above.
bool isBlockActiveZueri(int block, int h, int m) {
  switch (block) {
    case 0: return true;  // AES
    case 1: return true;  // ISCH
    case 2: return (m==13||m==47);  // DRI
    case 3: return (m==3||m==27||m==33||m==57||m==23||m==37);  // DRUE
    case 4: return (m==2||m==28||m==32||m==58||m==22||m==38);  // ZW
    case 5: return (m==2||m==28||m==32||m==58||m==1||m==29||m==31||m==59||m==21||m==39||m==22||m==38);  // EI
    case 6: return (m==21||m==39);  // N
    case 7: return (m==0||m==30||m==15||m==45||m==20||m==40);  // G'NAU
    case 8: return (m==6||m==54||m==16||m==44);  // SAECH
    case 9: return (m==6||m==54);  // S
    case 10: return (m==4||m==14||m==26||m==46||m==34||m==56||m==24||m==36);  // VIER
    case 11: return (m==7||m==53||m==17||m==43);  // SIEBAE
    case 12: return (m==12||m==48);  // ZWOELF
    case 13: return (m==5||m==25||m==35||m==55);  // FOEIF
    case 14: return (m==8||m==52||m==18||m==42);  // ACHT
    case 15: return (m==9||m==51||m==19||m==41);  // NUEUEN
    case 16: return ((m>=21&&m<25)||(m>35&&m<=39));  // AE
    case 17: return ((m>=20&&m<25)||(m>35&&m<=40));  // ZWAENZG
    case 18: return (m==10||m==50||(m>=13&&m<=19&&m!=15)||(m>=41&&m<=47&&m!=45));  // ZAEH
    case 19: return (m==11||m==49);  // ELF
    case 20: return (m==15||m==45);  // VIERTEL
    case 21: return !((m==0||m==15||m==30||m==45));  // MINUTAE
    case 22: return ((m>=1&&m<=24&&(h==0||h==12))||(m>=31&&m<=35));  // NACH
    case 23: return ((m>24&&m<=29)||(m>=36&&m<=59));  // VOR
    case 24: return (m>=1&&m<=24&&h!=0&&h!=12);  // AB
    case 25: return (m>=25&&m<=35);  // HALBI
    case 26: return ((m>=25&&(h==8||h==20))||(m<25&&(h==9||h==21)));  // NUENI
    case 27: return ((m>=25&&(h==6||h==18))||(m<25&&(h==7||h==19)));  // SIEBNI
    case 28: return ((m>=25&&(h==10||h==22))||(m<25&&(h==11||h==23)));  // ELFI
    case 29: return ((m>=25&&(h==1||h==13))||(m<25&&(h==2||h==14)));  // ZW
    case 30: return ((m>=25&&(h==1||h==13))||(m<25&&(h==2||h==14))||(m>=25&&(h==12||h==0))||(m<=25&&(h==1||h==13)));  // EI
    case 31: return ((m>=25&&(h==12||h==0))||(m<25&&(h==1||h==13)));  // S
    case 32: return ((m>=25&&(h==11||h==23)&&m<=35));  // ZWOELFI
    case 33: return ((m>=25&&(h==2||h==14))||(m<25&&(h==3||h==15)));  // DRUE
    case 34: return ((m>=25&&(h==4||h==16))||(m<25&&(h==5||h==17)));  // FOEIFI
    case 35: return ((m>=25&&(h==7||h==19))||(m<25&&(h==8||h==20)));  // ACHTI
    case 36: return ((m>=25&&(h==3||h==15))||(m<25&&(h==4||h==16)));  // VIERI
    case 37: return ((m>=25&&(h==5||h==17))||(m<25&&(h==6||h==18)));  // SECHSI
    case 38: return ((m>=25&&(h==9||h==21))||(m<25&&(h==10||h==22)));  // ZAEHNI
    case 39: return ((h>=6&&h<22&&h!=12&&!((h==11&&m>=36)))||(h==12&&m>=25));  // AM
    case 40: return ((h>=6&&h<11)||(h==11&&m<36));  // MORGAE
    case 41: return (h>12&&h<18);  // NA
    case 42: return ((h>12&&h<18)||(h>11&&h<13)||(h==11&&m>=36));  // MITTAG
    case 43: return (h>=18&&h<22);  // AABIG
    case 44: return ((h>=22||h<6)&&(h!=0||m>=25)&&(h!=23||m<=35));  // Z'
    case 45: return ((h>=23&&m>35)||(h<1&&m<25));  // MITTER
    case 46: return (h>=22||h<6);  // NACHT
    default: return false;
  }
}

// DE: Englisch: die Wortlogik steht in WordsEn.h.
// EN: English: the word logic is in WordsEn.h.
bool isBlockActiveEn(int block, int h, int m) {
  return (englishWords(h, m) & EN_BLOCK_WORDS[block]) != 0;
}

bool isBlockActive(int block, int h, int m) {
  if (language == "en") return isBlockActiveEn(block, h, m);
  return language == "zueri" ? isBlockActiveZueri(block, h, m) : isBlockActiveDe(block, h, m);
}

int matrixBlockCount() {
  if (language == "en") return MATRIX_BLOCK_COUNT_EN;
  return language == "zueri" ? MATRIX_BLOCK_COUNT_ZUERI : MATRIX_BLOCK_COUNT_DE;
}

// DE: Aus den Layouts erzeugt: Block-ID pro LED. LED 0 sitzt unten links, die Kette
//     laeuft zeilenweise (Serpentine) von unten nach oben; -1 = kein Block.
// EN: Generated from the layouts: block ID per LED. LED 0 is at the bottom left, the
//     chain runs row by row (serpentine) from bottom to top; -1 = no block.
static const int8_t LED_BLOCK_DE[256] = {
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
  -1, 47, 46, 46, 46, 46, 46, 45, 45, 45, 45, 45, 45, -1, -1, -1,
  -1, 43, 43, 43, 43, 43, 43, 43, -1, 44, 44, 44, 44, 44, 44, -1,
  -1, 42, 41, 41, 41, 41, 41, 41, 40, 40, 40, 40, 39, 39, 39, -1,
  -1, 34, 34, 35, 35, 36, -1, 37, 37, 37, -1, -1, 38, 38, 38, -1,
  -1, -1, -1, 33, 33, 33, 33, 32, 32, 32, 32, 31, 31, 31, 31, -1,
  -1, 28, 28, 28, 28, 28, 29, 29, 29, 29, 29, 30, 30, 30, 30, -1,
  -1, 27, 27, 27, 27, 26, 26, 26, 26, 26, 26, 25, 25, 25, 25, -1,
  -1, 22, 22, 22, 22, -1, 23, 23, 23, -1, 24, 24, 24, 24, -1, -1,
  -1, 21, 20, 20, 20, 20, 20, 20, 19, 19, 19, 19, 19, 19, 19, -1,
  -1, 16, 16, 16, 16, 16, 16, 16, 17, 17, 17, 17, 18, 18, 18, -1,
  -1, 15, 15, 15, 15, 14, 14, 14, 14, 13, 13, 13, 13, 13, 12, -1,
  -1, 6, 6, 7, 7, 8, 9, 10, 10, 10, 10, 11, 11, 11, 11, -1,
  -1, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 3, 3, 3, 3, -1,
  -1, -1, 0, 0, -1, 1, 1, 1, -1, 2, 2, 2, 2, 2, 2, -1,
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
};

static const int8_t LED_BLOCK_EN[256] = {
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
  -1, -1, -1, 54, 54, 54, 54, 54, 54, 54, 53, 53, 53, 53, 53, -1,
  -1, 49, 49, 49, 49, 49, 50, 50, 50, 50, 51, 51, 52, 52, 52, -1,
  -1, 48, 48, 48, 48, 48, 48, 48, -1, 47, 47, 47, -1, 46, 46, -1,
  -1, 44, 44, 44, 44, 44, 44, -1, 45, 45, 45, 45, 45, 45, -1, -1,
  -1, 43, 43, 43, 43, 42, 42, 42, 42, 41, 41, 41, 40, 40, 40, -1,
  -1, 36, 36, 36, 37, 38, 38, 38, 38, 38, 39, 39, 39, 39, 39, -1,
  -1, 35, 35, 34, 33, 33, 33, 32, 31, 31, 31, 31, 30, 30, 30, -1,
  -1, 26, 26, 26, 26, 26, 26, 27, -1, 28, 28, 29, 29, 29, 29, -1,
  -1, 25, 25, 25, 24, 24, 24, 24, 24, 23, 22, 22, 22, 22, 22, -1,
  -1, 19, 19, 19, 20, 20, 20, 20, 21, 21, 21, 21, 21, 21, 21, -1,
  -1, 18, 18, 17, 16, 16, 15, 15, 15, 15, 15, 14, 14, 14, 14, -1,
  -1, 7, 7, 7, 8, 9, 9, 10, 11, 11, 11, 12, 13, 13, 13, -1,
  -1, 6, 6, 6, 5, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, -1,
  -1, 0, 0, -1, 1, 1, -1, 2, 2, 2, 2, 2, 2, 2, -1, -1,
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
};

static const int8_t LED_BLOCK_ZUERI[256] = {
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
  -1, 46, 46, 46, 46, 46, 45, 45, 45, 45, 45, 45, -1, 44, -1, -1,
  -1, -1, 41, 41, 42, 42, 42, 42, 42, 42, 43, 43, 43, 43, 43, -1,
  -1, 40, 40, 40, 40, 40, -1, 39, 39, -1, 38, 38, 38, 38, 38, -1,
  -1, 36, 36, 36, 36, 36, -1, -1, 37, 37, 37, 37, 37, 37, -1, -1,
  -1, 35, 35, 35, 35, 35, -1, -1, 34, 34, 34, 34, 34, -1, -1, -1,
  -1, 29, 29, 30, 30, 31, 32, 32, 32, 32, 32, 32, 33, 33, 33, -1,
  -1, 28, 28, 28, 28, 27, 27, 27, 27, 27, 27, 26, 26, 26, 26, -1,
  -1, 22, 22, 22, 22, 23, 23, 23, 24, 24, 25, 25, 25, 25, 25, -1,
  -1, -1, 21, 21, 21, 21, 21, 21, 20, 20, 20, 20, 20, 20, 20, -1,
  -1, 16, -1, 17, 17, 17, 17, 17, 17, 18, 18, 18, 19, 19, 19, -1,
  -1, 15, 15, 15, 15, 14, 14, 14, 14, -1, -1, 13, 13, 13, 13, -1,
  -1, 10, 10, 10, 10, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, -1,
  -1, 9, 8, 8, 8, 8, 7, 7, 7, 7, 6, 5, 5, 4, 4, -1,
  -1, 0, 0, -1, 1, 1, 1, 1, -1, 2, 2, 2, 3, 3, 3, -1,
  -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
};

// DE: LED-Index des Sekundenrings, im Uhrzeigersinn ab Zeile 1 / Spalte 8 (= Sekunde 0).
// EN: LED index of the seconds ring, clockwise from row 1 / column 8 (= second 0).
static const uint8_t SECOND_LED[60] = {
  248, 247, 246, 245, 244, 243, 242, 241, 240, 239, 208, 207, 176, 175, 144, 143, 112, 111, 80, 79, 48, 47, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 31, 32, 63, 64, 95, 96, 127, 128, 159, 160, 191, 192, 223, 224, 255, 254, 253, 252, 251, 250, 249
};

static bool parseHexColor(const String &hex, uint8_t &r, uint8_t &g, uint8_t &b) {
  if (hex.length() != 7 || hex[0] != '#') return false;
  long v = strtol(hex.c_str() + 1, nullptr, 16);
  r = (v >> 16) & 0xFF;
  g = (v >> 8) & 0xFF;
  b = v & 0xFF;
  return true;
}

bool getLocalHMS(int &h, int &m, int &s) {
  time_t nowUtc;
  time(&nowUtc);
  if (nowUtc < 1700000000) {
    return false;
  }
  struct tm timeinfo;
  localtime_r(&nowUtc, &timeinfo);
  h = timeinfo.tm_hour;
  m = timeinfo.tm_min;
  s = timeinfo.tm_sec;
  return true;
}

// DE: Grobe Strombegrenzung: ca. 20 mA je Farbkanal bei Vollausschlag plus 1 mA
//     Ruhestrom je LED. Oberhalb der Grenze werden alle Werte skaliert.
// EN: Rough current limit: about 20 mA per colour channel at full scale plus 1 mA
//     idle current per LED. Above the limit all values are scaled down.
static void limitLedCurrent() {
  uint8_t *p = pixels.getPixels();
  uint32_t sum = 0;
  for (int i = 0; i < LED_COUNT * 3; i++) sum += p[i];
  uint32_t idle = LED_COUNT;
  uint32_t active = sum * 20UL / 255UL;
  if (idle + active <= LED_MAX_MILLIAMPS) return;
  uint32_t budget = LED_MAX_MILLIAMPS > idle ? LED_MAX_MILLIAMPS - idle : 0;
  uint32_t scale = active > 0 ? budget * 256UL / active : 0;
  for (int i = 0; i < LED_COUNT * 3; i++) p[i] = (uint8_t)((p[i] * scale) >> 8);
}

// DE: Liegt die Zeit im Nachtfenster? Das Fenster darf ueber Mitternacht gehen.
// EN: Is the time inside the night window? The window may span midnight.
static bool isNightTime(int h, int m) {
  if (!nightEnabled || nightFromMin == nightToMin) return false;
  int cur = h * 60 + m;
  if (nightFromMin < nightToMin) return cur >= nightFromMin && cur < nightToMin;
  return cur >= nightFromMin || cur < nightToMin;
}

// DE: Komplementaerfarbe (Farbton um 180 Grad gedreht). Weiss und Grau haben keine, dann Blau.
// EN: Complementary colour (hue turned by 180 degrees). White and grey have none, then blue.
static uint32_t complementColor(uint8_t r, uint8_t g, uint8_t b) {
  uint8_t high = max(r, max(g, b));
  uint8_t low = min(r, min(g, b));
  if (high - low < 40) return pixels.Color(0, 120, 255);
  int sum = high + low;
  return pixels.Color(sum - r, sum - g, sum - b);
}

// DE: Zeichnet dieselbe Anzeige wie die Web-Matrix: aktive Woerter in der Akzentfarbe,
//     im Sekundenring die aktuelle Sekunde (5er-Schritte voll, dazwischen halb).
// EN: Draws the same picture as the web matrix: active words in the accent colour,
//     the current second in the ring (multiples of 5 full, others half).
static void renderLeds() {
  pixels.clear();
  int h, m, s;
  if (getLocalHMS(h, m, s)) {
    uint8_t pct = isNightTime(h, m) ? nightBrightnessPct : brightnessPct;
    pixels.setBrightness(brightnessFromPct(pct));
    if (pct == 0) {
      pixels.show();  // Nachts aus / off at night
      return;
    }

    uint8_t r = 211, g = 47, b = 47;
    parseHexColor(accentColor, r, g, b);

    const int8_t *blockOfLed = (language == "en") ? LED_BLOCK_EN : (language == "zueri") ? LED_BLOCK_ZUERI : LED_BLOCK_DE;
    bool active[64];
    int count = matrixBlockCount();
    for (int i = 0; i < 64; i++) active[i] = (i < count) && isBlockActive(i, h, m);

    for (int i = 0; i < LED_COUNT; i++) {
      int8_t blk = blockOfLed[i];
      if (blk >= 0 && active[blk]) pixels.setPixelColor(i, r, g, b);
    }

    if (secondStyle == "complement") {
      // 5er-Schritte in Komplementaerfarbe / 5-second marks in the complementary colour
      pixels.setPixelColor(SECOND_LED[s], (s % 5 == 0) ? complementColor(r, g, b) : pixels.Color(r, g, b));
    } else {
      uint16_t scale = (s % 5 == 0) ? 255 : 128;
      pixels.setPixelColor(SECOND_LED[s], r * scale / 255, g * scale / 255, b * scale / 255);
    }
  }
  limitLedCurrent();
  pixels.show();
}

// DE: ---- Meldungen als Laufschrift ----
//     MSG_WIFI: nach dem Start mit WLAN, gruen: oben "WIFI", unten die IP-Adresse.
//     MSG_AP:   ohne WLAN dauerhaft, rot: oben "NO WIFI - NO TIME", unten AP und Passwort.
// EN: ---- Scrolling status messages ----
//     MSG_WIFI: after start with WiFi, green: "WIFI" on top, IP address below.
//     MSG_AP:   permanently without WiFi, red: "NO WIFI - NO TIME" on top, AP and password below.
enum MessageMode : uint8_t { MSG_NONE, MSG_WIFI, MSG_AP };
static MessageMode messageMode = MSG_NONE;
static unsigned long messageStart = 0;
static const uint16_t MSG_SCROLL_TABLE_MS[10] = {250, 200, 165, 135, 110, 90, 75, 60, 50, 40};  // ms pro Spalte je Stufe / ms per column for each level
static unsigned long msgScrollMs() {
  uint8_t level = scrollLevel < 1 ? 1 : (scrollLevel > 10 ? 10 : scrollLevel);
  return MSG_SCROLL_TABLE_MS[level - 1];
}
static const int MSG_GAP = 16;                   // Leerspalten zwischen Durchlaeufen / blank columns between passes
static const int MSG_TOP_ROW = 1;                // obere Zeile / upper line: rows 1-7
static const int MSG_BOTTOM_ROW = 9;             // untere Zeile / lower line: rows 9-15
static const int MSG_MIDDLE_ROW = 5;             // einzeilig mittig / single line centred: rows 5-11

// DE: Zeile/Spalte (1-basiert, oben links) -> LED-Nummer (LED 0 unten links, Serpentine).
// EN: Row/column (1-based, top left) -> LED number (LED 0 bottom left, serpentine).
static int ledIndexFor(int row, int col) {
  int k = 16 - row;
  int start = k * 16;
  return (k % 2 == 0) ? start + (col - 1) : start + (16 - col);
}

// DE: Kopie von Laufschrift und Darstellungen in voller Helligkeit fuer die Weboberflaeche.
// EN: Copy of ticker and displays at full brightness for the web interface.
static uint32_t webFrame[LED_COUNT];       // LED-Nummer -> 0xRRGGBB / LED number -> 0xRRGGBB
static bool webFrameActive = false;        // verdeckt gerade die Uhr / currently covers the clock

static void clearFrame() {
  pixels.clear();
  memset(webFrame, 0, sizeof(webFrame));
}

static void putPixel(int index, uint32_t color) {
  pixels.setPixelColor(index, color);
  webFrame[index] = color;
}

// DE: IP-Adresse mit fuehrenden Nullen, z.B. 192.168.001.050.
// EN: IP address with leading zeros, e.g. 192.168.001.050.
static String ipPadded(IPAddress ip) {
  char buf[20];
  snprintf(buf, sizeof(buf), "%03d.%03d.%03d.%03d", (int)ip[0], (int)ip[1], (int)ip[2], (int)ip[3]);
  return String(buf);
}

// DE: Spalten und Breite eines Zeichens in der gewaehlten Schrift (5x7 oder 3x5).
// EN: Columns and width of a character in the selected font (5x7 or 3x5).
static const uint8_t *glyphFor(char c, uint8_t &width) {
  if (fontSmall) return font3x5Glyph(c, width);
  width = 5;
  return font5x7Glyph(c);
}

static int fontHeight() {
  return fontSmall ? 5 : 7;
}

// DE: Breite des Textes in Spalten (1 Spalte Abstand zwischen den Zeichen).
// EN: Width of the text in columns (1 column spacing between characters).
static int textWidth(const String &text) {
  int w = 0;
  for (int i = 0; i < (int)text.length(); i++) {
    uint8_t gw;
    glyphFor(text[i], gw);
    w += gw + 1;
  }
  return w > 0 ? w - 1 : 0;
}

// DE: Zeichnet den Text in einem 7 Zeilen hohen Streifen ab firstRow (kleine Schrift
//     mittig darin), um offset Spalten nach rechts verschoben.
// EN: Draws the text in a 7 rows high band starting at firstRow (small font centred
//     in it), shifted right by offset columns.
static void drawText(const String &text, int firstRow, int offset, uint8_t r, uint8_t g, uint8_t b) {
  int height = fontHeight();
  int row0 = firstRow + (7 - height) / 2;
  int x0 = offset;
  for (int i = 0; i < (int)text.length(); i++) {
    uint8_t gw;
    const uint8_t *cols = glyphFor(text[i], gw);
    for (int cx = 0; cx < gw; cx++) {
      int x = x0 + cx;
      if (x < 0 || x >= 16) continue;
      for (int y = 0; y < height; y++) {
        if ((cols[cx] >> y) & 1) putPixel(ledIndexFor(row0 + y, x + 1), pixels.Color(r, g, b));
      }
    }
    x0 += gw + 1;
  }
}

static void startMessage(uint8_t mode) {
  messageMode = (MessageMode)mode;
  messageStart = millis();
}

// DE: Ohne gueltige Uhrzeit (NTP noch nicht synchron) laeuft "NO TIME" in blau.
//     Gibt true zurueck, solange die Meldung die Uhr verdeckt.
// EN: Without a valid time (NTP not yet synced) "NO TIME" scrolls in blue.
//     Returns true while the message covers the clock.
static bool noTimeTick() {
  static bool wasShown = false;
  static long lastStep = -1;
  int h, m, s;
  if (getLocalHMS(h, m, s)) {
    if (wasShown) {
      wasShown = false;
      ledDirty = true;
    }
    return false;
  }
  wasShown = true;

  long step = (long)(millis() / msgScrollMs());
  if (step == lastStep) return true;
  lastStep = step;

  const String text = "NO TIME";
  clearFrame();
  pixels.setBrightness(brightnessFromPct(brightnessPct));
  drawText(text, MSG_MIDDLE_ROW, 16 - (int)(step % (textWidth(text) + MSG_GAP)), 0, 0, 255);
  limitLedCurrent();
  pixels.show();
  return true;
}

// DE: Zeichnet die aktive Meldung. Gibt true zurueck, wenn sie die Uhr verdeckt.
// EN: Draws the active message. Returns true if it covers the clock.
static bool messageTick() {
  if (messageMode == MSG_NONE) return noTimeTick();

  String top, bottom;
  uint8_t r, g, b;
  if (messageMode == MSG_WIFI) {
    top = "WIFI";
    bottom = "IP: " + ipPadded(WiFi.localIP());
    r = 0; g = 255; b = 0;
  } else {
    top = "NO WIFI - NO TIME";
    bottom = "AP: " + ipPadded(WiFi.softAPIP());
    // DE: Nur das Standardpasswort anzeigen, ein selbst gesetztes nie auf der Uhr.
    // EN: Show only the default password, never a user-defined one on the clock.
    if (adminPassword == DEFAULT_ADMIN_PASSWORD) bottom += "  PW: " + adminPassword;
    r = 255; g = 0; b = 0;
  }

  unsigned long elapsed = millis() - messageStart;
  int topPeriod = textWidth(top) + MSG_GAP;
  int bottomPeriod = textWidth(bottom) + MSG_GAP;

  // DE: Die WLAN-Meldung endet nach der eingestellten Dauer.
  // EN: The WiFi message ends after the configured duration.
  if (messageMode == MSG_WIFI && elapsed >= (unsigned long)msgDurationSec * 1000UL) {
    messageMode = MSG_NONE;
    ledDirty = true;
    return false;
  }

  static long lastStep = -1;
  long step = (long)(elapsed / msgScrollMs());
  if (step == lastStep) return true;
  lastStep = step;

  clearFrame();
  pixels.setBrightness(brightnessFromPct(brightnessPct));
  drawText(top, MSG_TOP_ROW, 16 - (int)(step % topPeriod), r, g, b);
  drawText(bottom, MSG_BOTTOM_ROW, 16 - (int)(step % bottomPeriod), r, g, b);
  limitLedCurrent();
  pixels.show();
  return true;
}

// DE: ---- Darstellungstexte ----
//     Zu festen Zeiten laufen Texte und Animationen ueber die Matrix. Die Tabelle liegt als
//     Textdatei in LittleFS, eine Zeile je Eintrag, Felder durch Tabulator getrennt:
//     Art, Wert, Startzeit, Intervall, Wiederholungen, Dauer, Animation 1, 2, 3,
//     Textzeile 1, Textzeile 2, Titel (der Titel dient nur der Weboberflaeche).
//     Zeilen im frueheren Format werden beim Laden umgerechnet.
// EN: ---- Display texts ----
//     Texts and animations run across the matrix at set times. The table is a text file
//     in LittleFS, one line per entry, fields separated by tabs:
//     type, value, start time, interval, repeats, duration, animation 1, 2, 3,
//     text line 1, text line 2, title (the title is only used by the web interface).
//     Lines in the former format are converted when loading.
static const char *SHOWS_FILE = "/shows.tsv";
static const char *SHOWS_TMP_FILE = "/shows.tmp";
static const int SHOWS_MAX = 100;
static const size_t SHOWS_MAX_BYTES = 20000;
static const int SHOW_FIELDS = 12;
static Show shows[SHOWS_MAX];
static int showCount = 0;
static time_t showDueAt[SHOWS_MAX];  // wann faellig / when it became due
static time_t showUntil[SHOWS_MAX];  // Ende des Zeitfensters / end of the time window
static time_t countdownEnd = 0;      // Zeitpunkt der Null / moment of zero
static time_t playingDueAt = 0;      // Faelligkeit des laufenden Eintrags / due time of the running entry
static bool countdownDone = false;
static unsigned long countdownDoneAt = 0;
static String showData;  // gespeicherte Tabelle als Text / the stored table as text
static Show playing;
static bool showActive = false;
static bool testRunning = false;     // "Testen" im Webinterface / "test" in the web interface
static unsigned long showStart = 0;

// DE: Umlaute (UTF-8) auf die internen Codes der Matrix-Schriften abbilden.
// EN: Map umlauts (UTF-8) to the internal codes of the matrix fonts.
static String toMatrixText(String text) {
  text.trim();
  text.replace("Ä", "\x01");
  text.replace("ä", "\x01");
  text.replace("Ö", "\x02");
  text.replace("ö", "\x02");
  text.replace("Ü", "\x03");
  text.replace("ü", "\x03");
  return text;
}

// DE: Ganze Zahl im Bereich [low, high]; false bei anderem Inhalt.
// EN: Integer within [low, high]; false for anything else.
static bool parseNumber(const String &text, int low, int high, int &out) {
  if (text.isEmpty() || text.length() > 4) return false;
  for (size_t i = 0; i < text.length(); i++) {
    if (!isDigit(text[i])) return false;
  }
  out = text.toInt();
  return out >= low && out <= high;
}

// DE: Zeile an den Tabulatoren trennen; Anzahl Felder oder -1, wenn es zu viele sind.
// EN: Split a line at the tabs; number of fields, or -1 if there are too many.
static int splitFields(const String &row, String *field) {
  int count = 0;
  int start = 0;
  while (true) {
    if (count == SHOW_FIELDS) return -1;
    int tab = row.indexOf('\t', start);
    field[count++] = row.substring(start, tab < 0 ? row.length() : tab);
    if (tab < 0) return count;
    start = tab + 1;
  }
}

// DE: "hh:mm:ss" in Sekunden ab Mitternacht.
// EN: "hh:mm:ss" to seconds after midnight.
static bool parseClock(const String &text, uint32_t &seconds) {
  int h, m, s;
  if (text.length() != 8 || text[2] != ':' || text[5] != ':') return false;
  if (!parseNumber(text.substring(0, 2), 0, 23, h) || !parseNumber(text.substring(3, 5), 0, 59, m) ||
      !parseNumber(text.substring(6), 0, 59, s)) return false;
  seconds = h * 3600UL + m * 60UL + s;
  return true;
}

static bool parseAnimation(const String &name, uint8_t &animation) {
  if (name.isEmpty()) animation = ANIM_NONE;
  else if (name == "date") animation = ANIM_DATE;
  else if (name == "year") animation = ANIM_YEAR;
  else if (name == "firework") animation = ANIM_FIREWORK;
  else if (name == "countdown") animation = ANIM_COUNTDOWN;
  else if (name == "sleigh") animation = ANIM_SLEIGH;
  else return false;
  return true;
}

// DE: Eine Zeile der Tabelle pruefen und uebernehmen.
// EN: Validate one line of the table and take it over.
static bool parseShow(const String &row, Show &show) {
  String field[SHOW_FIELDS];
  if (splitFields(row, field) != SHOW_FIELDS || field[11].length() > 200) return false;

  int n = 0;
  if (field[0].length() != 1) return false;
  show.type = field[0][0];
  show.row = row;
  show.day = 0;
  show.month = 0;
  show.year = 0;
  if (show.type == 'W') {
    if (!parseNumber(field[1], 0, 6, n)) return false;
    show.day = n;
  } else if (show.type == 'M') {
    if (!parseNumber(field[1], 1, 31, n)) return false;
    show.day = n;
  } else if (show.type == 'F') {  // TT.MM. oder / or TT.MM.JJJJ
    int dot1 = field[1].indexOf('.');
    if (dot1 < 0) return false;
    int dot2 = field[1].indexOf('.', dot1 + 1);
    if (!parseNumber(field[1].substring(0, dot1), 1, 31, n)) return false;
    show.day = n;
    if (!parseNumber(field[1].substring(dot1 + 1, dot2 < 0 ? field[1].length() : dot2), 1, 12, n)) return false;
    show.month = n;
    String year = dot2 < 0 ? String() : field[1].substring(dot2 + 1);
    if (!year.isEmpty()) {
      if (!parseNumber(year, 2000, 2099, n)) return false;
      show.year = n;
    }
  } else if (show.type != 'D') {
    return false;
  }

  if (!parseClock(field[2], show.start) || !parseClock(field[3], show.interval)) return false;
  if (!parseNumber(field[4], 0, 9999, n)) return false;
  show.repeats = n;
  if (!parseNumber(field[5], 1, 3600, n)) return false;
  show.duration = n;

  bool animated = false;
  for (int i = 0; i < SHOW_ANIMATIONS; i++) {
    if (!parseAnimation(field[6 + i], show.animation[i])) return false;
    if (show.animation[i] != ANIM_NONE) animated = true;
  }

  if (field[9].length() > 200 || field[10].length() > 200) return false;
  show.line1 = toMatrixText(field[9]);
  show.line2 = toMatrixText(field[10]);
  return animated || !show.line1.isEmpty() || !show.line2.isEmpty();
}

// DE: Zeile im frueheren Format (Stunde, Minute, Sekunde getrennt, eine Animation) umrechnen.
//     Leere Stunde hiess "jede Stunde", leere Minute "jede Minute".
// EN: Convert a line in the former format (separate hour, minute, second, one animation).
//     An empty hour meant "every hour", an empty minute "every minute".
static String upgradeShowRow(const String &row) {
  String f[SHOW_FIELDS];
  int count = splitFields(row, f);
  if ((count != 9 && count != 10) || f[2].indexOf(':') >= 0) return row;

  bool everyHour = f[2].isEmpty();
  bool everyMinute = f[3].isEmpty();
  char start[12];
  snprintf(start, sizeof(start), "%02d:%02d:%02d", (int)f[2].toInt(), (int)f[3].toInt(), (int)f[4].toInt());
  const char *interval = everyMinute ? "00:01:00" : (everyHour ? "01:00:00" : "00:00:00");
  // Nur eine bestimmte Stunde, jede Minute / one particular hour only, every minute
  const char *repeats = (everyMinute && !everyHour) ? "59" : "0";

  return f[0] + '\t' + f[1] + '\t' + start + '\t' + interval + '\t' + repeats + '\t' + f[5] + '\t' +
         f[6] + "\t\t\t" + f[7] + '\t' + f[8] + '\t' + f[9];
}

// DE: Ganze Tabelle uebernehmen; erst wird alles geprueft, bei Fehlern bleibt die alte.
//     Unveraenderte Eintraege behalten ihr laufendes Zeitfenster, auch wenn sie verschoben wurden.
// EN: Take over the whole table; everything is checked first, on errors the old one stays.
//     Unchanged entries keep their running time window, even if they have been moved.
static bool loadShowTable(const String &data) {
  static time_t keptDueAt[SHOWS_MAX];
  static time_t keptUntil[SHOWS_MAX];
  for (int pass = 0; pass < 2; pass++) {
    int count = 0;
    int start = 0;
    while (start < (int)data.length()) {
      int end = data.indexOf('\n', start);
      if (end < 0) end = data.length();
      String row = data.substring(start, end);
      start = end + 1;
      if (row.isEmpty()) continue;
      Show show;
      if (count >= SHOWS_MAX || !parseShow(row, show)) return false;
      if (pass == 0) {
        keptDueAt[count] = 0;
        keptUntil[count] = 0;
        for (int i = 0; i < showCount; i++) {
          if (shows[i].row == row && showUntil[i] != 0) {
            keptDueAt[count] = showDueAt[i];
            keptUntil[count] = showUntil[i];
          }
        }
      } else {
        shows[count] = show;
      }
      count++;
    }
    if (pass == 1) {
      showCount = count;
      memset(showDueAt, 0, sizeof(showDueAt));
      memset(showUntil, 0, sizeof(showUntil));
      memcpy(showDueAt, keptDueAt, count * sizeof(time_t));
      memcpy(showUntil, keptUntil, count * sizeof(time_t));
    }
  }
  return true;
}

static void loadShowFile() {
  if (!LittleFS.begin(true)) {  // true: beim ersten Mal formatieren / format on first use
    Serial.println("LittleFS nicht verfuegbar / not available.");
    return;
  }
  if (!LittleFS.exists(SHOWS_FILE)) return;
  File file = LittleFS.open(SHOWS_FILE, "r");
  String stored = file.readString();
  file.close();

  // DE: Alte Zeilen umrechnen; gespeichert wird das neue Format erst beim naechsten Speichern.
  // EN: Convert old lines; the new format is written the next time the table is saved.
  String data;
  int start = 0;
  while (start < (int)stored.length()) {
    int end = stored.indexOf('\n', start);
    if (end < 0) end = stored.length();
    String row = stored.substring(start, end);
    start = end + 1;
    if (row.isEmpty()) continue;
    if (!data.isEmpty()) data += '\n';
    data += upgradeShowRow(row);
  }
  if (loadShowTable(data)) showData = data;
}

// DE: Zuerst in eine Hilfsdatei schreiben, damit ein Stromausfall die Tabelle nicht zerstoert.
// EN: Write to a temporary file first so that a power cut cannot destroy the table.
static bool writeShowFile() {
  File file = LittleFS.open(SHOWS_TMP_FILE, "w");
  if (!file) return false;
  size_t written = file.print(showData);
  file.close();
  if (written != showData.length()) return false;
  return LittleFS.rename(SHOWS_TMP_FILE, SHOWS_FILE);
}

// DE: Feuerwerk: Raketen steigen auf und zerplatzen in farbige Funken, die fallen und verglimmen.
// EN: Fireworks: rockets rise and burst into coloured sparks that fall and fade.
struct Rocket {
  float x, y, top;  // Spalte, Zeile, Explosionshoehe / column, row, burst height
  uint16_t hue;
  bool flying;
};
struct Spark {
  float x, y, vx, vy, life;  // life: 1 = neu / new, 0 = erloschen / gone
  uint16_t hue;
};
static const int ROCKET_COUNT = 3;
static const int SPARKS_PER_ROCKET = 16;
static const unsigned long FIREWORK_MS = 16000;    // ein Block Feuerwerk / one block of fireworks
static const unsigned long FIREWORK_STEP_MS = 50;  // ein Simulationsschritt / one simulation step
static Rocket rockets[ROCKET_COUNT];
static Spark sparks[ROCKET_COUNT * SPARKS_PER_ROCKET];

static void resetFireworks() {
  memset(rockets, 0, sizeof(rockets));
  memset(sparks, 0, sizeof(sparks));
}

static void stepFireworks() {
  for (int r = 0; r < ROCKET_COUNT; r++) {
    Rocket &rocket = rockets[r];
    Spark *burst = &sparks[r * SPARKS_PER_ROCKET];
    if (!rocket.flying) {
      bool burnedOut = true;
      for (int i = 0; i < SPARKS_PER_ROCKET; i++) {
        if (burst[i].life > 0) burnedOut = false;
      }
      if (burnedOut && random(8) == 0) {
        rocket = {(float)random(4, 14), 16.0f, (float)random(4, 9), (uint16_t)random(65536), true};
      }
      continue;
    }
    rocket.y -= 0.7f;
    if (rocket.y > rocket.top) continue;
    rocket.flying = false;
    for (int i = 0; i < SPARKS_PER_ROCKET; i++) {
      float angle = i * 2.0f * PI / SPARKS_PER_ROCKET;
      float speed = random(25, 60) / 100.0f;
      burst[i] = {rocket.x, rocket.y, cosf(angle) * speed, sinf(angle) * speed, 1.0f, rocket.hue};
    }
  }
  for (Spark &spark : sparks) {
    if (spark.life <= 0) continue;
    spark.x += spark.vx;
    spark.y += spark.vy;
    spark.vy += 0.025f;  // Schwerkraft / gravity
    spark.life -= 0.055f;
  }
}

static void setPixelAt(int row, int col, uint32_t color) {
  if (row >= 1 && row <= 16 && col >= 1 && col <= 16) putPixel(ledIndexFor(row, col), color);
}

static void drawFireworks() {
  static unsigned long lastStep = 0;
  if (millis() - lastStep >= FIREWORK_STEP_MS) {
    lastStep = millis();
    stepFireworks();
  }
  for (const Spark &spark : sparks) {
    if (spark.life <= 0) continue;
    setPixelAt(lroundf(spark.y), lroundf(spark.x), pixels.ColorHSV(spark.hue, 230, (uint8_t)(spark.life * 255)));
  }
  for (const Rocket &rocket : rockets) {
    if (rocket.flying) setPixelAt(lroundf(rocket.y), lroundf(rocket.x), pixels.Color(255, 200, 120));
  }
}

// DE: dueAt ist der Zeitpunkt, zu dem der Eintrag faellig war. Ein Countdown zaehlt bis zur
//     naechsten vollen Minute danach, auch wenn er etwas verspaetet beginnt.
// EN: dueAt is the moment the entry became due. A countdown runs to the next full minute
//     after it, even if it starts a little late.
static void startShow(const Show &show, time_t dueAt) {
  playing = show;
  playingDueAt = dueAt;
  showActive = true;
  testRunning = false;
  showStart = millis();
  countdownEnd = dueAt + 60 - dueAt % 60;  // naechste volle Minute / next full minute
  countdownDone = false;
  resetFireworks();
}

static bool showIsDue(const Show &show, const struct tm &t) {
  if (show.type == 'W' && t.tm_wday != show.day) return false;
  if (show.type == 'M' && t.tm_mday != show.day) return false;
  if (show.type == 'F' && (t.tm_mday != show.day || t.tm_mon + 1 != show.month ||
                           (show.year != 0 && t.tm_year + 1900 != show.year))) return false;

  // Startzeit, danach alle "interval" Sekunden bis Mitternacht
  // start time, then every "interval" seconds until midnight
  uint32_t now = t.tm_hour * 3600UL + t.tm_min * 60UL + t.tm_sec;
  if (now < show.start) return false;
  uint32_t since = now - show.start;
  if (since == 0) return true;
  if (show.interval == 0 || since % show.interval != 0) return false;
  return show.repeats == 0 || since / show.interval <= show.repeats;
}

// DE: Jeder faellige Eintrag oeffnet ein Zeitfenster von seiner Startzeit bis zum Ablauf der
//     Dauer. Verpasste Sekunden (z.B. waehrend der WLAN-Suche) werden nachgeholt.
// EN: Every due entry opens a time window from its start until its duration has passed.
//     Skipped seconds (e.g. during a WiFi scan) are caught up.
static void openDueWindows() {
  static time_t lastChecked = 0;
  time_t now = time(nullptr);
  if (now < 1700000000 || now == lastChecked) return;
  time_t from = (lastChecked == 0 || now - lastChecked > 10) ? now : lastChecked + 1;
  lastChecked = now;

  for (time_t at = from; at <= now; at++) {
    struct tm t;
    localtime_r(&at, &t);
    for (int i = 0; i < showCount; i++) {
      if (showIsDue(shows[i], t)) {
        showDueAt[i] = at;
        showUntil[i] = at + shows[i].duration;
      }
    }
  }
}

static bool hasAnimation(const Show &show, uint8_t animation) {
  for (int i = 0; i < SHOW_ANIMATIONS; i++) {
    if (show.animation[i] == animation) return true;
  }
  return false;
}

// DE: Waehlt, was gerade laeuft: Von allen offenen Zeitfenstern gewinnt der oberste Eintrag der
//     Tabelle. Verdeckte Eintraege laufen zeitlich weiter und erscheinen, sobald darueber
//     nichts mehr laeuft. Ein Test hat Vorrang vor allem.
// EN: Picks what is shown: of all open time windows the topmost entry of the table wins.
//     Covered entries keep running in time and appear once nothing above them is running.
//     A test takes precedence over everything.
static void selectShow() {
  if (testRunning) {
    if (millis() - showStart < playing.duration * 1000UL) return;
    testRunning = false;
    showActive = false;
    ledDirty = true;
  }
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  bool nightOff = isNightTime(t.tm_hour, t.tm_min) && nightBrightnessPct == 0;

  int top = -1;
  if (messageMode == MSG_NONE) {
    for (int i = 0; i < showCount; i++) {
      // Countdown auch nachts (Silvester) / countdowns run at night too (New Year's Eve)
      if (now < showUntil[i] && (!nightOff || hasAnimation(shows[i], ANIM_COUNTDOWN))) {
        top = i;
        break;
      }
    }
  }
  if (top < 0) {
    if (showActive) {
      showActive = false;
      ledDirty = true;
    }
    return;
  }
  // Jede Wiederholung beginnt von vorn / every repetition starts from the beginning
  if (!showActive || playing.row != shows[top].row || playingDueAt != showDueAt[top]) {
    startShow(shows[top], showDueAt[top]);
  }
}

// DE: Zeichen der 3x5-Schrift mit der linken oberen Ecke bei (row, col).
// EN: Character of the 3x5 font with its top left corner at (row, col).
static void drawSmallGlyph(char c, int row, int col, uint32_t color) {
  uint8_t width;
  const uint8_t *cols = font3x5Glyph(c, width);
  for (int x = 0; x < width; x++) {
    for (int y = 0; y < 5; y++) {
      if ((cols[x] >> y) & 1) setPixelAt(row + y, col + x, color);
    }
  }
}

static void drawSmallCentered(const String &text, int row, uint32_t color) {
  uint8_t width;
  int total = -1;
  for (size_t i = 0; i < text.length(); i++) {
    font3x5Glyph(text[i], width);
    total += width + 1;
  }
  int col = 1 + (16 - total) / 2;
  for (size_t i = 0; i < text.length(); i++) {
    drawSmallGlyph(text[i], row, col, color);
    font3x5Glyph(text[i], width);
    col += width + 1;
  }
}

// DE: "TT.MM." fuellt genau 16 Spalten: die Punkte stehen in den Zwischenraeumen auf der
//     Grundlinie und heben sich durch die Komplementaerfarbe von den Ziffern ab.
// EN: "dd.mm." fills exactly 16 columns: the dots sit in the gaps on the base line and
//     stand out from the digits by their complementary colour.
static void drawDayMonth(int day, int month, int row, uint32_t color, uint32_t dotColor) {
  drawSmallGlyph('0' + day / 10, row, 1, color);
  drawSmallGlyph('0' + day % 10, row, 5, color);
  setPixelAt(row + 4, 8, dotColor);
  drawSmallGlyph('0' + month / 10, row, 9, color);
  drawSmallGlyph('0' + month % 10, row, 13, color);
  setPixelAt(row + 4, 16, dotColor);
}

// DE: Animation "Datum": Wochentag + Tag/Monat, nach 5 s hochscrollen zu Tag/Monat + Jahr.
// EN: Animation "date": weekday + day/month, after 5 s scroll up to day/month + year.
static const unsigned long DATE_HOLD_MS = 5000;
static const unsigned long DATE_STEP_MS = 100;
static const int DATE_PITCH = 8;  // Zeilenabstand / line pitch
static const unsigned long DATE_CYCLE_MS = 2 * DATE_HOLD_MS + DATE_PITCH * DATE_STEP_MS;

static void drawDate(unsigned long ms, uint32_t color, uint32_t dotColor) {
  // Sprache der Wortuhr / language of the word clock
  static const char *const WEEKDAYS_DE[7] = {"SON", "MON", "DIE", "MIT", "DON", "FRE", "SAM"};
  static const char *const WEEKDAYS_EN[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  const char *const *weekdays = (language == "en") ? WEEKDAYS_EN : WEEKDAYS_DE;
  time_t now = time(nullptr);
  if (now < 1700000000) return;
  struct tm t;
  localtime_r(&now, &t);
  int offset = 0;
  if (ms >= DATE_HOLD_MS) offset = min((int)((ms - DATE_HOLD_MS) / DATE_STEP_MS) + 1, DATE_PITCH);
  drawSmallCentered(weekdays[t.tm_wday], 2 - offset, color);
  drawDayMonth(t.tm_mday, t.tm_mon + 1, 2 + DATE_PITCH - offset, color, dotColor);
  drawSmallCentered(String(t.tm_year + 1900), 2 + 2 * DATE_PITCH - offset, color);
}

// DE: Countdown in grossen Ziffern: die 3x5-Schrift doppelt vergroessert (6x10 je Ziffer).
// EN: Countdown in large digits: the 3x5 font at double size (6x10 per digit).
static void drawBigDigit(int digit, int col, uint32_t color) {
  uint8_t width;
  const uint8_t *cols = font3x5Glyph('0' + digit, width);
  for (int x = 0; x < width; x++) {
    for (int y = 0; y < 5; y++) {
      if (!((cols[x] >> y) & 1)) continue;
      for (int dx = 0; dx < 2; dx++) {
        for (int dy = 0; dy < 2; dy++) setPixelAt(4 + 2 * y + dy, col + 2 * x + dx, color);
      }
    }
  }
}

static void drawCountdown(int remaining, uint32_t color) {
  if (remaining >= 10) {
    drawBigDigit(remaining / 10, 2, color);
    drawBigDigit(remaining % 10, 10, color);
  } else {
    drawBigDigit(remaining, 6, color);
  }
}

// DE: Jahreszahl gross auf zwei Zeilen ("20" oben, "27" unten, 5x7-Schrift). "when" bestimmt
//     das Jahr: beim Countdown dessen Ende, an Silvester also das neue Jahr.
// EN: The year in large digits on two lines ("20" above "27", 5x7 font). "when" decides the
//     year: after a countdown its end, so on New Year's Eve the new year.
static const unsigned long YEAR_MS = 4000;

static void drawYear(time_t when, uint32_t color) {
  if (when < 1700000000) return;
  struct tm t;
  localtime_r(&when, &t);
  int year = t.tm_year + 1900;
  const int digits[4] = {year / 1000, year / 100 % 10, year / 10 % 10, year % 10};
  for (int i = 0; i < 4; i++) {
    const uint8_t *cols = font5x7Glyph('0' + digits[i]);
    int row = i < 2 ? 1 : 9;
    int col = i % 2 == 0 ? 3 : 9;
    for (int x = 0; x < 5; x++) {
      for (int y = 0; y < 7; y++) {
        if ((cols[x] >> y) & 1) setPixelAt(row + y, col + x, color);
      }
    }
  }
}

// DE: Animation "Rentierschlitten": eine Figur, die von rechts nach links ueber die Matrix
//     faehrt, darunter wandernde Schneepunkte. Die Beine wechseln zwischen gestreckt und
//     angezogen. Jedes Zeichen ist ein Pixel, '.' ist aus, die Buchstaben sind Farben.
// EN: Animation "reindeer sleigh": a figure crossing the matrix from right to left above
//     moving snow dots. The legs alternate between stretched and tucked. Each character is
//     one pixel, '.' is off, the letters are colours.
static const int SLEIGH_WIDTH = 21;
static const int SLEIGH_HEIGHT = 12;
static const int SLEIGH_TOP_ROW = 3;                     // oberste Zeile der Figur / top row of the figure
static const int SLEIGH_STEPS = 16 + SLEIGH_WIDTH + 1;   // rein, durch und raus / in, across and out
static const unsigned long SLEIGH_STEP_MS = 120;         // eine Spalte / one column
static const char *const SLEIGH_SPRITE[SLEIGH_HEIGHT] = {
  "..t.t..........R.....",
  "...t..........RRw....",
  ".t.b.........RRRR....",
  "Rbbb.........hhww....",
  ".bbb.........wwww....",
  "..bbbbbb.....RRRR..G.",
  "..bbbbbbgggggRRRR.GGB",
  "..bbbbbb....RRRRRRRRR",
  "..b....b....RRRRRRRRR",
  ".b......b....g.....g.",
  "b........b..ggggggggg",
  "...........g........."
};
static const int SLEIGH_LEG_ROW = 8;                     // erste Beinzeile / first leg row
static const char *const SLEIGH_LEGS_TUCKED[3] = {       // angezogene Beine / tucked legs
  "...b..b.....RRRRRRRRR",
  "....bb.......g.....g.",
  "............ggggggggg"
};

// DE: Farben fuer die LEDs abgestimmt: sie wirken dort heller und blasser als am Bildschirm.
// EN: Colours tuned for the LEDs: they look brighter and paler there than on a screen.
static uint32_t sleighColor(char c) {
  switch (c) {
    case 'R': return pixels.Color(255, 0, 0);      // Rot / red
    case 'b': return pixels.Color(120, 40, 0);     // Braun, Rentier / brown, reindeer
    case 't': return pixels.Color(180, 120, 50);   // Geweih / antlers
    case 'g': return pixels.Color(255, 140, 0);    // Gold, Kufen und Leine / gold, runners and rein
    case 'w': return pixels.Color(255, 255, 255);  // Bart / beard
    case 'h': return pixels.Color(255, 110, 50);   // Gesicht / face
    case 'G': return pixels.Color(0, 200, 0);      // Geschenk / present
    case 'B': return pixels.Color(0, 60, 255);     // Geschenk / present
    default: return 0;
  }
}

static void drawSleigh(unsigned long ms) {
  int step = (int)((ms / SLEIGH_STEP_MS) % SLEIGH_STEPS);
  int left = 17 - step;  // Spalte des linken Rands / column of the left edge
  bool tucked = (step / 2) % 2 == 1;
  for (int y = 0; y < SLEIGH_HEIGHT; y++) {
    bool legs = tucked && y >= SLEIGH_LEG_ROW && y < SLEIGH_LEG_ROW + 3;
    const char *row = legs ? SLEIGH_LEGS_TUCKED[y - SLEIGH_LEG_ROW] : SLEIGH_SPRITE[y];
    for (int x = 0; x < SLEIGH_WIDTH; x++) {
      uint32_t color = sleighColor(row[x]);
      if (color) setPixelAt(SLEIGH_TOP_ROW + y, left + x, color);
    }
  }
  // Schnee in der untersten Zeile / snow in the bottom row
  for (int col = 1; col <= 16; col++) {
    if ((col - 3 - step) % 3 == 0) setPixelAt(16, col, pixels.Color(20, 35, 90));
  }
}

// DE: Dauer eines Durchlaufs einer Animation. Der Countdown zaehlt hier mit dem Teil nach der
//     Null (Jahreszahl und Feuerwerk).
// EN: Length of one pass of an animation. The countdown counts with its part after zero
//     (year and fireworks).
static unsigned long animationLength(uint8_t animation) {
  if (animation == ANIM_DATE) return DATE_CYCLE_MS;
  if (animation == ANIM_YEAR) return YEAR_MS;
  if (animation == ANIM_FIREWORK) return FIREWORK_MS;
  if (animation == ANIM_COUNTDOWN) return YEAR_MS + FIREWORK_MS;
  if (animation == ANIM_SLEIGH) return SLEIGH_STEPS * SLEIGH_STEP_MS;
  return 0;
}

static void drawAnimation(uint8_t animation, unsigned long ms, uint8_t r, uint8_t g, uint8_t b) {
  uint32_t color = pixels.Color(r, g, b);
  if (animation == ANIM_DATE) {
    drawDate(ms, color, complementColor(r, g, b));
  } else if (animation == ANIM_YEAR) {
    drawYear(time(nullptr), color);
  } else if (animation == ANIM_FIREWORK) {
    drawFireworks();
  } else if (animation == ANIM_SLEIGH) {
    drawSleigh(ms);
  } else if (animation == ANIM_COUNTDOWN) {
    if (ms < YEAR_MS) drawYear(countdownEnd, color);
    else drawFireworks();
  }
}

// DE: Lauftext des Eintrags, ms seit Beginn des Durchlaufs.
// EN: Scrolling text of the entry, ms since the start of the pass.
static void drawShowText(unsigned long ms, unsigned long steps, uint8_t r, uint8_t g, uint8_t b) {
  int offset = 16 - (int)((ms / msgScrollMs()) % steps);
  if (!playing.line1.isEmpty() && !playing.line2.isEmpty()) {
    drawText(playing.line1, MSG_TOP_ROW, offset, r, g, b);
    drawText(playing.line2, MSG_BOTTOM_ROW, offset, r, g, b);
  } else {
    drawText(playing.line1.isEmpty() ? playing.line2 : playing.line1, MSG_MIDDLE_ROW, offset, r, g, b);
  }
}

// DE: Zeichnet den laufenden Eintrag: Text, dann Animation 1, 2 und 3, danach von vorn. Ein
//     Countdown laeuft immer zuerst, die Reihenfolge beginnt nach der Null. Gibt true zurueck,
//     solange der Eintrag die Uhr verdeckt.
// EN: Draws the running entry: text, then animation 1, 2 and 3, then from the start. A
//     countdown always runs first, the sequence starts after zero. Returns true while the
//     entry covers the clock.
static bool showTick() {
  if (!showActive) return false;
  unsigned long elapsed = millis() - showStart;  // das Ende bestimmt selectShow() / selectShow() ends it
  static unsigned long lastFrame = 0;
  if (millis() - lastFrame < 30) return true;
  lastFrame = millis();

  // Countdown immer in Tageshelligkeit / a countdown always uses the day brightness
  bool countdown = hasAnimation(playing, ANIM_COUNTDOWN);
  uint8_t pct = brightnessPct;
  int h, m, s;
  if (!countdown && getLocalHMS(h, m, s) && isNightTime(h, m) && nightBrightnessPct > 0) {
    pct = nightBrightnessPct;
  }
  uint8_t r = 211, g = 47, b = 47;
  parseHexColor(accentColor, r, g, b);
  clearFrame();
  pixels.setBrightness(brightnessFromPct(pct));

  bool hasText = !playing.line1.isEmpty() || !playing.line2.isEmpty();
  unsigned long steps = max(textWidth(playing.line1), textWidth(playing.line2)) + 16;  // ein Durchlauf / one pass
  unsigned long textMs = hasText ? steps * msgScrollMs() : 0;

  long remaining = countdown ? (long)(countdownEnd - time(nullptr)) : 0;
  if (remaining > 0) {
    drawCountdown(min(remaining, 60L), pixels.Color(r, g, b));
  } else {
    unsigned long t = elapsed;
    if (countdown) {
      if (!countdownDone) {
        countdownDone = true;
        countdownDoneAt = millis();
      }
      t = millis() - countdownDoneAt;
    }

    unsigned long total = textMs;
    int parts = hasText ? 1 : 0;
    int last = -1;  // letzte belegte Animation / last used animation slot
    for (int i = 0; i < SHOW_ANIMATIONS; i++) {
      if (playing.animation[i] == ANIM_NONE) continue;
      total += animationLength(playing.animation[i]);
      parts++;
      last = i;
    }
    // Ein einzelner Teil laeuft durch (das Datum bleibt stehen), mehrere wechseln sich ab
    // a single part just runs on (the date stays), several take turns
    if ((parts > 1 || countdown) && total > 0) t %= total;

    if (hasText && (last < 0 || t < textMs)) {
      drawShowText(t, steps, r, g, b);
    } else {
      t -= textMs;
      for (int i = 0; i <= last; i++) {
        unsigned long length = animationLength(playing.animation[i]);
        if (length == 0) continue;
        if (t < length || i == last) {
          drawAnimation(playing.animation[i], t, r, g, b);
          break;
        }
        t -= length;
      }
    }
  }
  limitLedCurrent();
  pixels.show();
  return true;
}

static void ledTick() {
  openDueWindows();
  selectShow();
  webFrameActive = showTick() || messageTick();
  if (webFrameActive) return;

  static unsigned long lastCheck = 0;
  unsigned long now = millis();
  if (now - lastCheck < 50) return;
  lastCheck = now;

  int h, m, s;
  int key = getLocalHMS(h, m, s) ? (h * 3600 + m * 60 + s) : -1;
  static unsigned long settleAt = 0;
  if (ledDirty || key != lastLedKey) {
    ledDirty = false;
    lastLedKey = key;
    renderLeds();
    // DE: Nach Aenderungen das Bild kurz darauf nochmals senden: so wird ein durch
    //     WLAN-Last gestoerter Frame korrigiert.
    // EN: Send the picture once more shortly after a change: this repairs a frame
    //     that was disturbed by WiFi load.
    settleAt = now + 300;
  } else if (settleAt != 0 && (long)(now - settleAt) >= 0) {
    settleAt = 0;
    renderLeds();
  }
}

static void ledBootTest() {
  uint8_t r = 211, g = 47, b = 47;
  parseHexColor(accentColor, r, g, b);
  for (int i = 0; i < LED_COUNT; i++) {
    pixels.clear();
    pixels.setPixelColor(i, r, g, b);
    pixels.show();
    delay(4);
  }
  pixels.clear();
  pixels.show();
}

void handleMessageSettingsGet() {
  server.send(200, "application/json",
              "{\"speed\":" + String(scrollLevel) + ",\"duration\":" + String(msgDurationSec) +
              ",\"font\":" + String(fontSmall ? 1 : 0) + "}");
}

void handleMessageSettingsSave() {
  int speed = server.arg("speed").toInt();
  int duration = server.arg("duration").toInt();
  int font = server.arg("font").toInt();
  if (!server.hasArg("speed") || !server.hasArg("duration") || !server.hasArg("font") ||
      speed < 1 || speed > 10 || duration < 5 || duration > 60 || font < 0 || font > 1) {
    server.send(400, "text/plain", "Ungueltige Werte.");
    return;
  }
  scrollLevel = (uint8_t)speed;
  msgDurationSec = (uint8_t)duration;
  fontSmall = (font == 1);
  prefs.begin("wordclock", false);
  prefs.putUChar("scroll", scrollLevel);
  prefs.putUChar("msgdur", msgDurationSec);
  prefs.putBool("fontsm", fontSmall);
  prefs.end();
  server.send(200, "application/json", "{\"status\":\"saved\"}");
}

// DE: Spielt die WLAN-Meldung nochmals ab, um die Geschwindigkeit zu testen.
// EN: Replays the WiFi message to test the scrolling speed.
void handleMessageTest() {
  if (staConnected) startMessage(MSG_WIFI);
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

// DE: Farben aller 256 Felder (RRGGBB, zeilenweise von oben links), solange Laufschrift oder
//     Darstellung die Uhr verdecken, sonst nur "0".
// EN: Colours of all 256 cells (RRGGBB, row by row from the top left) while a ticker or display
//     covers the clock, otherwise just "0".
void handleFrame() {
  String out = "0";
  if (webFrameActive) {
    static const char DIGITS[] = "0123456789abcdef";
    out = "";
    out.reserve(LED_COUNT * 6);
    for (int row = 1; row <= 16; row++) {
      for (int col = 1; col <= 16; col++) {
        uint32_t color = webFrame[ledIndexFor(row, col)];
        for (int shift = 20; shift >= 0; shift -= 4) out += DIGITS[(color >> shift) & 0xF];
      }
    }
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain", out);
}

void handleShowsGet() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain; charset=utf-8", showData);
}

void handleShowsSave() {
  String data = server.arg("data");
  if (data.length() > SHOWS_MAX_BYTES || !loadShowTable(data)) {
    server.send(400, "text/plain", "Ungueltige Eintraege / invalid entries.");
    return;
  }
  showData = data;
  if (!writeShowFile()) {
    server.send(500, "text/plain", "Speichern fehlgeschlagen / saving failed.");
    return;
  }
  server.send(200, "application/json", "{\"status\":\"saved\"}");
}

// DE: Spielt einen Eintrag sofort ab, ohne ihn zu speichern.
// EN: Plays an entry immediately without storing it.
void handleShowTest() {
  Show show;
  if (!parseShow(server.arg("entry"), show)) {
    server.send(400, "text/plain", "Ungueltiger Eintrag / invalid entry.");
    return;
  }
  startShow(show, time(nullptr));
  countdownEnd = time(nullptr) + 60 - show.start % 60;  // Test: sofort die volle Laenge / full length at once
  testRunning = true;
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleShowStop() {
  showActive = false;
  testRunning = false;
  memset(showUntil, 0, sizeof(showUntil));
  ledDirty = true;
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleMatrixState() {
  int h, m;
  if (!getLocalHourMinute(h, m)) {
    server.send(200, "application/json", "{\"synced\":false,\"language\":\"" + language + "\",\"active\":[]}");
    return;
  }

  String json = "{\"synced\":true,\"language\":\"" + language + "\",\"active\":[";
  bool first = true;
  int blockCount = matrixBlockCount();
  for (int b = 0; b < blockCount; b++) {
    if (isBlockActive(b, h, m)) {
      if (!first) json += ",";
      json += String(b);
      first = false;
    }
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void handleWifiForget() {
  prefs.begin("wordclock", false);
  prefs.remove("ssid");
  prefs.remove("password");
  prefs.end();

  server.send(200, "application/json", "{\"status\":\"forgotten\"}");
  delay(500);
  ESP.restart();
}

void handleUiLanguageGet() {
  server.send(200, "application/json", "{\"language\":\"" + uiLanguage + "\"}");
}

void handleUiLanguageSave() {
  String lang = server.arg("language");
  if (lang != "de" && lang != "en") {
    server.send(400, "text/plain", "Ungueltige Sprache.");
    return;
  }
  uiLanguage = lang;
  prefs.begin("wordclock", false);
  prefs.putString("uilang", uiLanguage);
  prefs.end();
  server.send(200, "application/json", "{\"status\":\"saved\"}");
}

// DE: Anmeldung: eigene Login-Seite (nur Passwort) mit Session-Cookie. Basic Auth
//     wird nicht angefordert (der Browser-Dialog verlangt einen Benutzernamen),
//     aber weiterhin angenommen, fuer den Firmware-Upload mit curl.
// EN: Login: own login page (password only) with a session cookie. Basic Auth is not
//     requested (the browser dialog insists on a user name) but still accepted,
//     for firmware uploads with curl.
String sessionToken;  // NVS "token", neu bei jeder Passwortaenderung / renewed on every password change

void renewSessionToken() {
  char buf[33];
  for (int i = 0; i < 4; i++) snprintf(buf + 8 * i, 9, "%08lx", (unsigned long)esp_random());
  sessionToken = buf;
  prefs.begin("wordclock", false);
  prefs.putString("token", sessionToken);
  prefs.end();
}

// DE: Setzt das Passwort auf den Standard zurueck (wenn die Uhr ihren Hotspot oeffnet).
// EN: Resets the password to the default (when the clock opens its own hotspot).
void resetAdminPassword() {
  if (adminPassword == DEFAULT_ADMIN_PASSWORD) return;
  adminPassword = DEFAULT_ADMIN_PASSWORD;
  prefs.begin("wordclock", false);
  prefs.remove("adminpw");
  prefs.end();
  renewSessionToken();
  Serial.println("Zugangspasswort auf den Standard zurueckgesetzt.");
}

bool isAuthorized() {
  String cookies = "; " + server.header("Cookie") + ";";
  if (!sessionToken.isEmpty() && cookies.indexOf("; wcsession=" + sessionToken + ";") >= 0) return true;
  return server.authenticate([](HTTPAuthMethod mode, String, String *) -> String * {
    return mode == BASIC_AUTH ? new String(adminPassword) : NULL;
  });
}

void sendLoginPage(int code, bool wrongPassword) {
  bool en = (uiLanguage == "en");
  String html = F("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>ESP-WordClock</title><style>"
    "body{margin:0;background:#1565C0;color:#fff;font-family:-apple-system,'Segoe UI',Roboto,Arial,sans-serif}"
    "form{max-width:320px;margin:15vh auto;padding:0 20px}h1{font-size:1.5rem}"
    "label{display:block;margin-bottom:4px;font-size:.9rem}"
    "input{width:100%;box-sizing:border-box;padding:8px;font-size:1rem;margin-bottom:16px;color:#fff;"
    "background:rgba(255,255,255,.15);border:1px solid rgba(255,255,255,.6);border-radius:4px}"
    "button{background:#fff;color:#1565C0;border:0;border-radius:4px;padding:10px 18px;font-weight:600;font-size:1rem;cursor:pointer}"
    "</style></head><body><form method=\"post\" action=\"/login\"><h1>ESP-WordClock</h1>");
  if (wrongPassword) html += en ? F("<p>Wrong password.</p>") : F("<p>Falsches Passwort.</p>");
  html += F("<label for=\"p\">");
  html += en ? F("Password") : F("Passwort");
  html += F("</label><input id=\"p\" name=\"password\" type=\"password\" autocomplete=\"current-password\" autofocus required>"
    "<button type=\"submit\">");
  html += en ? F("Log in") : F("Anmelden");
  html += F("</button></form></body></html>");
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "text/html; charset=utf-8", html);
}

void handleLogin() {
  if (server.arg("password") != adminPassword) {
    delay(500);  // bremst Ausprobieren / slows down password guessing
    sendLoginPage(401, true);
    return;
  }
  server.sendHeader("Set-Cookie", "wcsession=" + sessionToken + "; Path=/; HttpOnly; SameSite=Strict");
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

void handleLoginRedirect() {
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

bool checkAuth() {
  if (isAuthorized()) return true;
  server.send(401, "text/plain", "Anmeldung erforderlich.");
  return false;
}

void onAuth(const char *uri, HTTPMethod method, WebServer::THandlerFunction handler) {
  server.on(uri, method, [handler]() {
    if (checkAuth()) handler();
  });
}

// DE: Seiten der Weboberflaeche: ohne Anmeldung erscheint stattdessen die Login-Seite.
// EN: Pages of the web interface: without a session the login page is shown instead.
void onPage(const char *uri) {
  server.on(uri, HTTP_GET, []() {
    if (!isAuthorized()) {
      sendLoginPage(200, false);
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    handleRoot();
  });
}

void handlePasswordSave() {
  String pw = server.arg("password");
  if (pw.length() < 4 || pw.length() > 64) {
    server.send(400, "text/plain", "Das Passwort muss 4 bis 64 Zeichen lang sein.");
    return;
  }
  adminPassword = pw;
  prefs.begin("wordclock", false);
  prefs.putString("adminpw", adminPassword);
  prefs.end();
  renewSessionToken();  // alle Browser neu anmelden / all browsers must log in again
  server.send(200, "application/json", "{\"status\":\"saved\"}");
}

// DE: Firmware-Upload per HTTP (curl -u x -F firmware=@WordClock.ino.bin http://IP/update).
//     Bewusst kein ArduinoOTA: dort baut der ESP die Verbindung zum PC auf, was an
//     einer Firewall zwischen IoT- und PC-Netz scheitert.
// EN: Firmware upload via HTTP (curl -u x -F firmware=@WordClock.ino.bin http://IP/update).
//     Deliberately no ArduinoOTA: there the ESP connects back to the PC, which fails
//     behind a firewall between the IoT and the PC network.
bool updateAuthOk = false;
String updateError;

void handleUpdateUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    updateError = "";
    updateAuthOk = isAuthorized();
    if (!updateAuthOk) return;
    Serial.printf("Firmware-Update gestartet: %s\n", up.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) updateError = Update.errorString();
  } else if (!updateAuthOk || !updateError.isEmpty()) {
    return;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) updateError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_END) {
    if (!Update.end(true)) updateError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    updateError = "Upload abgebrochen.";
  }
}

void handleUpdateDone() {
  bool authOk = checkAuth();
  if (!authOk || !Update.isFinished()) {
    if (Update.isRunning()) Update.abort();
    if (authOk) {
      server.send(500, "text/plain", "Update fehlgeschlagen: " +
        (updateError.isEmpty() ? String("keine Firmware-Datei empfangen.") : updateError));
    }
    return;
  }
  server.send(200, "text/plain", "Update OK, Neustart...");
  Serial.println("Firmware-Update erfolgreich, Neustart.");
  delay(500);
  ESP.restart();
}

bool connectToSavedWifi() {
  prefs.begin("wordclock", true);
  String ssid = prefs.getString("ssid", "");
  String password = prefs.getString("password", "");
  prefs.end();

  if (ssid.isEmpty()) {
    return false;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < STA_CONNECT_TIMEOUT_MS) {
    delay(250);
  }
  return WiFi.status() == WL_CONNECTED;
}

void startFallbackAP() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID);  // ohne Passwort = offenes Netz / no password = open network
}

void setup() {
  Serial.begin(115200);

  pixels.begin();
  pixels.clear();
  pixels.show();

  prefs.begin("wordclock", true);
  accentColor = prefs.getString("color", DEFAULT_ACCENT_COLOR);
  secondStyle = prefs.getString("secondstyle", DEFAULT_SECOND_STYLE);
  language = prefs.getString("lang", DEFAULT_LANGUAGE);
  uiLanguage = prefs.getString("uilang", "de");
  brightnessPct = prefs.getUChar("bright", DEFAULT_BRIGHTNESS_PCT);
  nightEnabled = prefs.getBool("nightOn", false);
  nightFromMin = prefs.getUShort("nightFrom", 22 * 60);
  nightToMin = prefs.getUShort("nightTo", 6 * 60);
  nightBrightnessPct = prefs.getUChar("nightBr", 5);
  scrollLevel = prefs.getUChar("scroll", DEFAULT_SCROLL_LEVEL);
  msgDurationSec = prefs.getUChar("msgdur", DEFAULT_MSG_DURATION_SEC);
  fontSmall = prefs.getBool("fontsm", false);
  adminPassword = prefs.getString("adminpw", DEFAULT_ADMIN_PASSWORD);
  sessionToken = prefs.getString("token", "");
  prefs.end();
  pixels.setBrightness(brightnessFromPct(brightnessPct));

  loadShowFile();

  if (LED_BOOT_TEST) ledBootTest();

  staConnected = connectToSavedWifi();
  if (staConnected) {
    Serial.print("Verbunden, IP-Adresse: ");
    Serial.println(WiFi.localIP());

    configTzTime(TZ_INFO, NTP_SERVER1, NTP_SERVER2);
  } else {
    startFallbackAP();
    resetAdminPassword();
    Serial.print("Fallback-AP aktiv, IP-Adresse: ");
    Serial.println(WiFi.softAPIP());
  }

  if (MDNS.begin(MDNS_HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.print("Erreichbar unter http://");
    Serial.print(MDNS_HOSTNAME);
    Serial.println(".local");
  }

  if (sessionToken.isEmpty()) renewSessionToken();  // erst nach WLAN-Start: echter Zufall / only after WiFi start: true randomness
  const char *headerKeys[] = {"Cookie"};
  server.collectHeaders(headerKeys, 1);

  onPage("/");
  onPage("/index.html");
  onPage("/config");
  onPage("/config/basic");
  onPage("/config/display");
  onPage("/config/ticker");
  onPage("/config/shows");
  onAuth("/api/frame", HTTP_GET, handleFrame);
  onAuth("/api/shows", HTTP_GET, handleShowsGet);
  onAuth("/api/shows", HTTP_POST, handleShowsSave);
  onAuth("/api/shows/test", HTTP_POST, handleShowTest);
  onAuth("/api/shows/stop", HTTP_POST, handleShowStop);
  server.on("/login", HTTP_GET, handleLoginRedirect);
  server.on("/login", HTTP_POST, handleLogin);
  onAuth("/api/ui-language", HTTP_GET, handleUiLanguageGet);
  onAuth("/api/ui-language", HTTP_POST, handleUiLanguageSave);
  onAuth("/scan", HTTP_GET, handleScan);
  onAuth("/wifi/status", HTTP_GET, handleWifiStatus);
  onAuth("/wifi/save", HTTP_POST, handleWifiSave);
  onAuth("/wifi/forget", HTTP_POST, handleWifiForget);
  onAuth("/api/time", HTTP_GET, handleTime);
  onAuth("/api/matrix-state", HTTP_GET, handleMatrixState);
  onAuth("/api/color", HTTP_GET, handleColorGet);
  onAuth("/api/color", HTTP_POST, handleColorSave);
  onAuth("/api/message-settings", HTTP_GET, handleMessageSettingsGet);
  onAuth("/api/message-settings", HTTP_POST, handleMessageSettingsSave);
  onAuth("/api/message-test", HTTP_POST, handleMessageTest);
  onAuth("/api/night", HTTP_GET, handleNightGet);
  onAuth("/api/night", HTTP_POST, handleNightSave);
  onAuth("/api/brightness", HTTP_GET, handleBrightnessGet);
  onAuth("/api/brightness", HTTP_POST, handleBrightnessSave);
  onAuth("/api/second-style", HTTP_GET, handleSecondStyleGet);
  onAuth("/api/second-style", HTTP_POST, handleSecondStyleSave);
  onAuth("/api/language", HTTP_GET, handleLanguageGet);
  onAuth("/api/language", HTTP_POST, handleLanguageSave);
  onAuth("/api/password", HTTP_POST, handlePasswordSave);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.begin();

  startMessage(staConnected ? MSG_WIFI : MSG_AP);
}

void loop() {
  server.handleClient();
  ledTick();
}
