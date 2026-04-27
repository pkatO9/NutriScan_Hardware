// ============================================================
// button_test.cpp  —  4-button + OLED hardware validation
// Compile with:  pio run -e esp32cam_test --target upload
//
// Pins:  SCAN=IO0(onboard)  UP=12  DOWN=13  SELECT=2
// I2C:   SDA=14  SCL=15  (no conflict with buttons)
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

// ── OLED (same config as working test sketch) ────────────────
U8G2_SH1106_128X64_NONAME_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);

// ── Button pins ──────────────────────────────────────────────
// GPIO 0  = camera XCLK — off limits.
// GPIO 16 = PSRAM — off limits (causes boot loop).
// GPIO 14 shares with I2C SDA — safe between OLED writes.
#define BUTTON_SCAN   14
#define BUTTON_UP     12
#define BUTTON_DOWN   13
#define BUTTON_SELECT  2

// ── Per-button debounce tracker ──────────────────────────────
struct Btn {
  uint8_t     pin;
  bool        last;
  uint32_t    lastMs;
  const char* label;
};

static Btn buttons[] = {
  { BUTTON_UP,     HIGH, 0, "UP"     },
  { BUTTON_DOWN,   HIGH, 0, "DOWN"   },
  { BUTTON_SELECT, HIGH, 0, "SELECT" },
  { BUTTON_SCAN,   HIGH, 0, "SCAN"   },
};
static const int BTN_COUNT   = 4;
static const int DEBOUNCE_MS = 60;

// ── Runtime state ─────────────────────────────────────────────
static String lastAction = "---";
static int    pressCount = 0;

// ── Draw status on OLED ───────────────────────────────────────
static void redraw() {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);

  display.drawStr(0, 10, "=== Button Test ===");

  // Last pressed
  String line2 = "Last: " + lastAction;
  display.drawStr(0, 22, line2.c_str());

  // Total count
  String line3 = "Presses: " + String(pressCount);
  display.drawStr(0, 34, line3.c_str());

  // Live held-state: bracket = currently held
  display.drawStr(0, 46, "Live:");
  String live = "";
  for (int i = 0; i < BTN_COUNT; i++) {
    bool held = (digitalRead(buttons[i].pin) == LOW);
    live += held ? "[" : " ";
    live += buttons[i].label[0];   // first letter only (U D S Sc)
    live += held ? "]" : " ";
    if (i < BTN_COUNT - 1) live += " ";
  }
  display.drawStr(36, 46, live.c_str());

  // Pin legend
  display.drawStr(0, 58, "UP=12 DN=13 SEL=2 SCN=0");

  display.sendBuffer();
}

// ── Setup ─────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(500);

  Wire.begin(14, 15);   // SDA=14, SCL=15
  display.begin();

  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(20, 25, "Button Test");
  display.drawStr(8,  40, "Press any button");
  display.sendBuffer();

  for (int i = 0; i < BTN_COUNT; i++) {
    pinMode(buttons[i].pin, INPUT_PULLUP);
  }

  Serial.println("Button test ready");
  Serial.println("SCAN=IO0  UP=12  DOWN=13  SELECT=2");
  delay(1500);
  redraw();
}

// ── Loop ──────────────────────────────────────────────────────
void loop() {
  bool changed = false;
  uint32_t now = millis();

  for (int i = 0; i < BTN_COUNT; i++) {
    bool cur = digitalRead(buttons[i].pin);

    if (cur != buttons[i].last && (now - buttons[i].lastMs) >= (uint32_t)DEBOUNCE_MS) {
      buttons[i].lastMs = now;
      buttons[i].last   = cur;

      if (cur == LOW) {
        pressCount++;
        lastAction = String(buttons[i].label) + " pressed";
        Serial.printf("[PRESS]   %s\n", buttons[i].label);
        changed = true;
      } else {
        Serial.printf("[RELEASE] %s\n", buttons[i].label);
        changed = true;
      }
    }
  }

  if (changed) redraw();
}
