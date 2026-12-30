<!-- Made by Alaric Shiran -->
# Wireless printing for an Ender 3 Pro (SKR Mini E3 V2)

The ESP32 hosts a small website on your WiFi. You upload G-code from your PC,
press Print, and the ESP32 feeds the file to the printer. The PC can be off
during the print.

![A PC or phone sends G-code over WiFi to the ESP32, which feeds it to the printer over four wires](docs/images/overview.svg)

| On a PC | On a phone |
|---|---|
| <img src="docs/images/website-printing.png" width="440" alt="Website during a print: progress, temperatures, Pause and Cancel buttons, file list"> | <img src="docs/images/website-phone.png" width="230" alt="Website on a phone in dark mode, ready to print"> |

<img src="docs/images/website-upload.png" width="480" alt="Dark mode during an upload: bar with percentage, speed, time left and a Cancel upload button">

*The real website, shown with sample files and temperatures. Switch between Auto, Light
and Dark at the top. Each phone or PC remembers its own choice.*

**What it can do**
- Upload from the browser, or straight from PrusaSlicer, OrcaSlicer or Cura
- Start, pause, resume and cancel a print, with live temperatures and time left
- Emergency stop
- Preheat, home and move the printer before a print
- Password on the website, and nothing is sent to the internet
- Light and dark mode, with bars for loading, uploading, heating and printing

**Contents:** [Put it on the ESP32](#1-put-it-on-the-esp32) ·
[WiFi](#2-connect-it-to-your-wifi) ·
[Wiring](#3-wire-it-to-the-printer) ·
[First print](#4-first-print) ·
[SD card](#5-add-the-microsd-module-later) ·
[Slicer](#6-print-straight-from-your-slicer) ·
[Password and privacy](#password-and-privacy) ·
[How it behaves](#how-it-behaves) ·
[How it works](#how-it-works)

**Tested so far:** the print logic against a simulated printer, and the website, password,
internet block and slicer uploads in an ESP32 emulator. **Not tested yet:** a real board, WiFi, the SD
card, the slicer programs themselves, or your printer. Stay beside the printer for the first few prints.

## What's here

| File | What it is |
|---|---|
| `Ender3Wireless/` | The program. Open `Ender3Wireless.ino` in the Arduino IDE. |
| `Ender3Wireless/config.h` | Pins, serial speed, names. Change settings here. |
| `firmware/Ender3Wireless-firmware.bin` | The same program ready to flash, for an ESP32-WROOM-32 with 4 MB flash. |
| `test/` | Simulated-printer tests that run on a PC. |
| `docs/images/` | The pictures on this page. |

## 1. Put it on the ESP32

These steps are for a normal ESP32 (the metal cover says ESP32-WROOM-32). An S3,
C3 or S2 needs different pins, and the ready-made file won't work on it.

Do this with the ESP32 **disconnected from the printer**.

**Quick way, no install.** In Chrome or Edge on a PC, open Espressif's
[esptool-js](https://espressif.github.io/esptool-js/), connect to the board,
add `firmware/Ender3Wireless-firmware.bin` at flash address `0x0`, and program it. Then
press the EN (reset) button on the board. If it won't connect, hold BOOT while
connecting.

**Arduino IDE way, if you want to change the code.**
1. In Preferences, add this Boards Manager URL:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. In Boards Manager, install **esp32** by Espressif. It was built with 3.3.5.
3. Open `Ender3Wireless.ino`, choose the board **ESP32 Dev Module** and its port,
   and press Upload. No extra libraries are needed.

## 2. Connect it to your WiFi

1. On your phone or PC, join the WiFi **Ender3-Setup**, password **printer123**.
2. A setup page should open. If it doesn't, go to `http://192.168.4.1`.
3. Pick your home network (2.4 GHz only) and enter its password. Then choose a
   password for the printer's website, at least 4 characters.
4. Go back to your home WiFi and open **http://ender3.local**. If that name doesn't
   work, use the number address. It is in the Arduino Serial Monitor (115200 baud),
   and on the printer's screen once the printer is wired up.

<img src="docs/images/wifi-setup.png" width="260" alt="Setup page asking for the network name, its password and a website password">

Wrong password or new router? Hold the BOOT button for 3 seconds to start over.
This clears the WiFi and the website password.

## 3. Wire it to the printer

Switch the printer off **and unplug it** first. Use the header marked **TFT**, and
follow the labels printed on the boards, not the order in the picture.

![Wiring diagram. The same connections are listed in the tables below](docs/images/wiring.svg)

| TFT header | ESP32 |
|---|---|
| TX2 | GPIO16 |
| RX2 | GPIO17 |
| GND | GND |
| 5V | 5V (or VIN) |
| RST | leave empty |

- TX goes to RX and RX to TX. That is why the names cross over.
- 5V must only go to the ESP32's 5V/VIN pin. On any other pin it destroys the board.
- Never have the 5V wire and the ESP32's USB cable connected at the same time.
- If the ESP32 keeps restarting, the 5V supply is too weak. Remove the 5V wire, keep
  GND, and power the ESP32 from a USB charger.

Switch the printer on. The website should say **Printer connected** and show the
temperatures within a few seconds.

**If it says Printer not connected**
1. Check that TX2 goes to GPIO16 and RX2 to GPIO17.
2. Check the printer's Marlin firmware. The TFT port must be on, at the same speed as
   `PRINTER_BAUD` in `config.h`. BTT's own V2.0 source and Marlin's example for this
   board both use `SERIAL_PORT 2` and `BAUDRATE 115200`, which is what this expects.
   Custom firmware may differ.

## 4. First print

1. Upload a very small, short file. Without an SD card the space is about 1.9 MB.
2. Press Print, then press again to confirm that the bed is clear.
3. Try Pause, Resume, Cancel and Emergency stop while you are beside the printer.
   After an emergency stop, switch the printer off and on.

The **Prepare** box heats, homes and moves the printer when nothing is printing.
The move buttons unlock after Home, and lock again when the motors time out.

<img src="docs/images/website-prepare.png" width="480" alt="Prepare box with preheat, cool down, home and move buttons">

## 5. Add the microSD module later

Buy an SPI module marked **3.3V**, and format the card as FAT32.

| microSD module | ESP32 |
|---|---|
| CS | GPIO5 |
| SCK | GPIO18 |
| MISO | GPIO19 |
| MOSI | GPIO23 |
| VCC | 3V3 |
| GND | GND |

Restart the ESP32 and it uses the card by itself. The Files box says which storage
is in use. Files already in the ESP32's own memory are not copied over.

## 6. Print straight from your slicer

Open **Send files straight from your slicer** at the bottom of the website. It shows
the address and API key to copy.

| Slicer | Where to enter them |
|---|---|
| PrusaSlicer | Add a **physical printer**, host type **OctoPrint** |
| OrcaSlicer | WiFi icon beside the printer, host type **OctoPrint** |
| Cura | Install the **OctoPrint Connection** plugin, then add the address by hand |

Uploading and printing in one step starts the printer at once, so check that the bed
is clear first. The slicer uses the API key, not the website password, so anyone with
the key can start a print.

## Password and privacy

**Password**
- Each browser asks once and then stays logged in for up to a year, or until you log
  out or change the password.
- Change it, or log out, under **Website password** at the bottom of the website.
  Changing it logs out every other browser. The slicer's API key stays the same.
- After 5 wrong tries, logging in is locked for 30 seconds.
- Forgot it? Hold the BOOT button for 3 seconds, then set up the WiFi and password again.

**Nothing leaves your home network**
- The program never contacts the internet: no cloud, accounts, update checks or
  statistics. The website loads nothing from outside either.
- As a second barrier, the ESP32 throws away the router's address as its way out, so it
  can only reach devices on your home network. The website also tells the browser
  to refuse connections to anywhere else.
- Your PC and phone must therefore be on the same network as the ESP32, not on a guest WiFi.
- Inside your home network the website uses plain HTTP, so someone already on your WiFi
  with the right tools could read the password. Use one you don't use anywhere else.
- Don't forward a port to the ESP32 on your router.

## How it behaves

- **WiFi drops:** the print carries on.
- **Cancel:** heaters and fan go off, the nozzle lifts 10 mm and the motors release.
  Moves the printer has already received finish first, so it can take a few seconds.
  For anything urgent, use Emergency stop or the printer's power switch.
- **Emergency stop:** tells Marlin to halt at once, with one press and no confirmation.
  It is instant when the firmware has `EMERGENCY_PARSER` on, as BTT's own V2.0 source
  does. Without it, the stop can come late. The printer must then be switched off and on.
  It travels over WiFi, so the power switch is still the surest way.
- **Time left:** uses the slicer's own estimate when the file has one (PrusaSlicer,
  OrcaSlicer and Cura), otherwise it is worked out from progress after the first minute.
- **Preheat:** goes off by itself after 30 minutes if no print starts.
- **Pause:** the nozzle lifts and moves to the spot set in `config.h`
  (X5 Y200 by default). After 30 minutes the nozzle heater goes off, and Resume heats
  it again. The bed stays hot.
- **End of a print:** heaters are always switched off, even if the file forgets to.
- **ESP32 restarts during a print:** the print is lost, and the heaters go off as
  soon as it reaches the printer again.
- **ESP32 loses power or a wire comes off during a print:** nothing can tell the
  printer to cool down, so it **stays hot**. Don't leave it unattended.
- Uploads and deletes are blocked during a print, so the print can't stutter.
- The upload bar counts what the ESP32 has really stored. The buttons, including
  Emergency stop, keep working during an upload.
- Don't use it while you print from the printer's own SD card.

![Simulated temperatures: during a 40 minute pause the nozzle switches off after 30 minutes while the bed stays at 60 °C, then Resume reheats the nozzle](docs/images/temperatures.svg)

## How it works

What the buttons do:

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Printing: Print
    Printing --> Paused: Pause
    Paused --> Printing: Resume
    Printing --> Cancelling: Cancel or file error
    Paused --> Cancelling: Cancel
    Printing --> Finishing: end of file
    Cancelling --> Idle: heaters off
    Finishing --> Idle: heaters off
    Printing --> Idle: emergency stop or no answer
```

The ESP32 sends one line at a time and waits for the printer to accept it. Every
line has a number and a checksum, so a damaged line is noticed and sent again:

```mermaid
sequenceDiagram
    participant B as Browser
    participant E as ESP32
    participant P as Printer
    B->>E: Upload file, press Print
    E->>P: Line 41 + checksum
    P-->>E: ok
    E->>P: Line 42 + checksum (damaged on the way)
    P-->>E: Resend 42
    E->>P: Line 42 again
    P-->>E: ok
    loop every 3 seconds
        E->>P: Temperatures?
        P-->>E: Nozzle 200, bed 60
    end
    B->>E: Status?
    E-->>B: Progress and temperatures
```

| Part of the code | Job |
|---|---|
| `PrinterEngine.cpp` | Sends the file, handles resends, heating, pause and cancel |
| `HttpServer.cpp` | Talks to several browsers at once and keeps their connections open |
| `Ender3Wireless.ino` | WiFi, website, password, internet block, slicer requests, file storage |
| `page.h` | The website itself |

What keeps it smooth:

- Printing runs as its own task with a higher priority than the website, so a slow
  browser can't hold up a print.
- The next 16 KB of the file are always read ahead, so a short pause of the SD card
  doesn't reach the printer.
- The printer's answer wakes the ESP32 at once, instead of being noticed at the next look.
- Moves are sent without the spaces inside them, which Marlin doesn't need.
- Pages stay in the browser and are only fetched again when they change.
- Uploads are stored in 16 KB pieces, which SD cards handle better than small ones.

## Running the tests

    g++ -std=c++17 test/test_engine.cpp Ender3Wireless/PrinterEngine.cpp -o t && ./t
