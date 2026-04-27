# NutriScan Hardware

ESP32-CAM firmware for the NutriScan food recognition device. Captures food images, shows a live preview on an SH1106 OLED, sends the image to the NutriScan Flask server for AI identification, and lets the user browse results and portion sizes using 4 physical buttons.

---

## User Flow

```
Power on
  └─ OLED shows "NutriScan / Starting..." → WiFi connects → "Ready / Press SCAN"

Press SCAN
  └─ Flash fires → grayscale preview shown on OLED
  └─ JPEG sent to Flask server
  └─ Food menu appears (e.g. "Apple  > Small  Large")

Press UP        → scroll through food size options
Press SELECT    → confirm option → portion size screen appears

Press UP        → cycle portion: Small (0.5x) → Regular (1x) → Large (1.5x) → Double (2x)
Press SELECT    → fetch nutrition → OLED shows Cal / Protein / Sugar / Fat

Press DOWN (anywhere) → go back one screen
Press SCAN (anywhere) → reset and scan a new item
```

---

## Hardware Required

| Component | Details |
|---|---|
| ESP32-CAM | AI Thinker board (ESP32-S chip) |
| OLED display | SH1106 128×64 I2C |
| Buttons | 4× momentary push buttons |
| Resistors | None needed (internal pull-ups used) |
| Flash LED | Onboard (GPIO 4) — already on the board |

---

## Wiring

### OLED (SH1106 I2C)

| OLED pin | ESP32-CAM GPIO |
|---|---|
| VCC | 3.3V |
| GND | GND |
| SDA | GPIO 14 |
| SCL | GPIO 15 |

### Buttons

Each button: one leg to the GPIO pin, other leg to **GND**. No resistors needed.

| Button | GPIO | Function |
|---|---|---|
| SCAN | 14 | Capture + send to server (shares SDA — safe between updates) |
| UP | 12 | Scroll menu up / cycle portion preset |
| DOWN | 13 | Undo / go back one screen |
| SELECT | 2 | Confirm current choice and advance |

### Pins to avoid

| GPIO | Reason |
|---|---|
| 0 | Camera XCLK — cannot be used as button |
| 16 | Connected to PSRAM — causes boot loop if set as INPUT |
| 26, 27 | Camera internal I2C (SCCB) |
| 5, 18, 19, 21–23, 25, 34–36, 39 | Camera data/sync lines |

---

## Software Setup

### Requirements
- VS Code with the PlatformIO IDE extension  
  (or PlatformIO CLI: `pip install platformio`)
- ESP32-CAM connected via USB (FTDI adapter or CH340 cable)

### Steps

**1. Clone the repository**
```bash
git clone <your-repo-url>
cd NutriScan_Hardware
```

**2. Open in VS Code**

Open the `NutriScan_Hardware` folder. PlatformIO will auto-detect the project.

**3. Update WiFi credentials and server IP**

Edit `src/main.cpp`:
```cpp
const char* ssid     = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";
const char* serverUrl = "http://192.168.X.X:5001/upload_hardware";
```

Replace `192.168.X.X` with the local IP of the machine running the Flask server (find it with `ipconfig getifaddr en0` on macOS or `ipconfig` on Windows). Both devices must be on the same WiFi network.

**4. Flash the firmware**
```bash
~/.platformio/penv/bin/pio run -e esp32cam --target upload
```

Or use the PlatformIO sidebar in VS Code → Upload button under `esp32cam`.

**5. Open serial monitor (optional, for debugging)**
```bash
~/.platformio/penv/bin/pio device monitor --baud 115200
```

---

## Two Build Environments

| Environment | Command | Purpose |
|---|---|---|
| `esp32cam` | `pio run -e esp32cam --target upload` | Production firmware — full app with camera, WiFi, ONNX flow |
| `esp32cam_test` | `pio run -e esp32cam_test --target upload` | Button + OLED test only — no camera or WiFi needed |

Flash `esp32cam_test` first when testing new hardware wiring. It shows each button name on the OLED when pressed and reports press/release events over Serial.

---

## Libraries Used

| Library | Version | Purpose |
|---|---|---|
| `olikraus/U8g2` | ^2.35 | SH1106 OLED driver |
| `esp32-camera` | bundled | OV2640 camera driver |
| `WiFi` | bundled | WiFi connectivity |
| `HTTPClient` | bundled | HTTP POST to Flask server |
| `Wire` | bundled | I2C for OLED |

All dependencies are declared in `platformio.ini` and downloaded automatically on first build.

---

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| Boot loop (keeps restarting) | GPIO 16 set as INPUT (PSRAM conflict) | Never use GPIO 16 for buttons |
| Boot loop after `Wire.begin(14,15)` | `pinMode(14, INPUT_PULLUP)` overrides I2C config | Do not call `pinMode` on GPIO 14 — Wire owns it |
| Server error 500 | Google Sheet column name mismatch | Columns are normalised on load — check `app.py` data loading section |
| `Server Error: -1` on OLED | ESP32 can't reach Flask server | Check IP address in `serverUrl` and that both are on same WiFi |
| OLED blank | Wrong I2C address or SDA/SCL pins | Confirm wiring: SDA=14, SCL=15, address=0x3C |
| Camera failed on OLED | Camera init error | Check serial monitor; ensure nothing else uses camera pins |
