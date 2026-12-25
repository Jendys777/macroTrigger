# macroTrigger

A DIY macro pad powered by an **ATmega32U4** microcontroller (Arduino Micro / Pro Micro / Leonardo) with a 4×3 keypad, rotary encoder, NeoPixel RGB LEDs, and a 128×64 I2C OLED display.

> **3D Models:** [Printables – macroTrigger](https://www.printables.com/model/1269446-macrotrigger)

---

## Features

- **4×3 Matrix Keypad** – 8 programmable macro keys (`1`–`8`) + 4 control keys (`A`–`D`)
- **Rotary Encoder with Push Button** – Volume control, mode switching, brightness adjustment, play/pause, and LED column toggle
- **128×64 SSD1306 OLED Display** – Shows active mode, last triggered macro, and menu state
- **13× NeoPixel RGB LEDs** – 7 static colors, a **smooth flowing rainbow wave** (~50 FPS, gamma-corrected HSV), adjustable brightness (`0`–`250`), and a toggleable right LED column (white vs. matching active color/rainbow)
- **Persistent Settings (EEPROM)** – Automatically saves active mode, LED color/effect, brightness, and right-column setting across reboots
- **USB HID Keyboard & Media** – Sends standard keyboard shortcuts, extended function keys (`F13`–`F22`), and media controls
- **Low Memory Footprint (V4 Optimized)** – Custom zero-heap OLED driver (`Wire.h`), matrix scanner, and Gray-code encoder decoder (~16 KB Flash / ~586 B static SRAM, leaving plenty of room for customization)

---

## Modes

The 8 macro keys (`1`–`8`) adapt based on the selected mode:

| Mode | OLED Label | Key Output (`1`–`8`) |
| --- | --- | --- |
| **1** | `Mode 1` | `F15` – `F22` |
| **2** | `Mode 2` | `Ctrl` + `F15` – `F22` |
| **3** | `Mode 3` | `Ctrl` + `Alt` + `F15` – `F22` |
| **4** | `Windows M` | Windows shortcuts (see below) |

### Mode 4 – Windows Shortcuts

| Key | Action | Shortcut |
| --- | --- | --- |
| `1` | Show Desktop | `Win` + `D` |
| `2` | Hard Delete | `Shift` + `Delete` |
| `3` | Clipboard History | `Win` + `V` |
| `4` | Task Manager | `Ctrl` + `Shift` + `Esc` |
| `5` | Close Window | `Alt` + `F4` |
| `6` | Lock PC | `Win` + `L` |
| `7` | Virtual Desktop Left | `Ctrl` + `Win` + `←` |
| `8` | Virtual Desktop Right | `Ctrl` + `Win` + `→` |

---

## Controls & Menus

### Control Keys (`A`–`D`)

| Key | Normal / Mode Select (`menu 0` & `1`) | LED Editor (`menu 2`) |
| --- | --- | --- |
| `A` | Single press: toggle **Mode Select**; double-press (<500 ms): open **LED Editor** | Return to main screen |
| `B` | Press: `F13` + toggle indicator LED (`LED 10` red/default); double-press: `F14` | Same |
| `C` | Next media track | Next LED color / Rainbow |
| `D` | Previous media track | Previous LED color / Rainbow |

### Rotary Encoder

| Menu | Rotate | Press Button |
| --- | --- | --- |
| **Main (`menu 0`)** | Volume Up / Down | Play / Pause |
| **Select MODE (`menu 1`)** | Switch mode (`1`–`4`, saved to EEPROM) | — |
| **LED Editor (`menu 2`)** | Adjust brightness (`0`–`250`, step `10`, saved to EEPROM) | Toggle right LED column (`LED 8`–`12`) between **white** and **active color / rainbow** (saved to EEPROM; `LED 10` stays red while `B` toggle is active) |

---

## Required Libraries

Only two external Arduino libraries are required (built-in `Wire` and `EEPROM` are already included with Arduino):

- `Adafruit_NeoPixel`
- `HID-Project`

*(No longer requires `Adafruit_SSD1306`, `Adafruit_GFX`, `Keypad`, or `Encoder`.)*

---

## Update Notes (V4)

### Hassle-Free Flashing
You no longer need to manually reset the board (shorting `RST` and `GND`) or hold any buttons to upload new firmware—just connect macroTrigger over USB and upload directly from your IDE.

*(Optional recovery mode: if an upload ever gets stuck, unplug the device, press and hold the rotary encoder button while plugging it back in until the LEDs glow **orange**, then upload and replug.)*

### Optimization & Lighting Updates
- Major Flash and SRAM reduction (~11.3 KB Flash and ~1.5 KB peak RAM saved compared to the previous version).
- Fixed EEPROM boot validation, LED wrap-around saving, encoder deadzone, menu double-press state reset, and non-blocking button debounce.
- Added a smooth **rainbow wave** effect as a new color option (alongside the 7 static colors) in the LED Editor.
- Added encoder button toggle in the LED Editor to switch the right LED column between white and the active color/rainbow.

---

## Support & Usage

If you have any questions, please read the manual first. If you still need help, feel free to reach out at **info@bojler.org**.

> **Note:** Please **do not redistribute or sell this product** without my permission.
