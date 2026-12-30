// Made by Alaric Shiran
// Everything you might want to change is in this file.
#pragma once

// ---------- Wires to the printer (SKR Mini E3 V2, header marked TFT) ----------
#define PRINTER_RX_PIN 16      // ESP32 pin wired to TX2 on the printer board
#define PRINTER_TX_PIN 17      // ESP32 pin wired to RX2 on the printer board
#define PRINTER_BAUD   115200  // must match BAUDRATE in the printer's Marlin firmware

// ---------- Wires to the microSD module (optional) ----------
// Without a module, files are kept in the ESP32's own memory (under 2 MB).
#define SD_CS_PIN   5
#define SD_SCK_PIN  18
#define SD_MISO_PIN 19
#define SD_MOSI_PIN 23
#define SD_SPEED_HZ 10000000  // 20000000 is faster, but only with short wires and a 3.3V-only module

// ---------- Network ----------
#define DEVICE_NAME    "ender3"         // the site is http://ender3.local
#define SETUP_AP_NAME  "Ender3-Setup"   // WiFi network the ESP32 makes on first start
#define SETUP_AP_PASS  "printer123"     // at least 8 characters
#define WIFI_RESET_PIN 0                // BOOT button: hold 3 s to choose WiFi and password again

// ---------- Where the head goes when you press Pause ----------
#define PARK_X        5     // mm
#define PARK_Y        200   // mm
#define PARK_LIFT_Z   5     // mm above the print
#define PARK_RETRACT  2     // mm of filament
#define PAUSE_HOTEND_OFF_MIN 30   // nozzle heater goes off after this long paused

// ---------- Preheat buttons (nozzle, bed in degrees C) ----------
#define PREHEAT_PLA_NOZZLE   200
#define PREHEAT_PLA_BED      60
#define PREHEAT_PETG_NOZZLE  235
#define PREHEAT_PETG_BED     80
#define PREHEAT_OFF_MIN      30   // heaters go off if no print starts in this time

// Marlin's own motor timeout, put back after each print (seconds)
#define STEPPER_TIMEOUT_S 120
