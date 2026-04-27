#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "esp_camera.h"

// ── Function prototypes ───────────────────────────────────────
void captureAndSend();
void processServerResponse(String data);
void parseOptions(String data);
void drawIdleScreen();
void drawMenu();
void drawQuantityScreen();
void showNutritionScreen();
void parseNutrition(String data);
bool buttonPressed(int pin, bool &last);
camera_config_t buildConfig(pixformat_t format, framesize_t size);



// =====================================================
// WIFI CONFIG
// =====================================================

const char* ssid     = "TP-Link_22E8";
const char* password = "91187345";



// =====================================================
// SERVER URL
// =====================================================

const char* serverUrl =
    "http://192.168.0.104:5001/upload_hardware";

// =====================================================
// OLED  (SH1106, 128×64, hardware I2C)
// Same config as the working test sketch:
//   Wire.begin(14, 15)  then  display.begin()
// =====================================================

U8G2_SH1106_128X64_NONAME_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);

// Y baselines for a 5-line layout with u8g2_font_6x10_tr (10 px)
#define L1 10
#define L2 22
#define L3 34
#define L4 46
#define L5 58



// =====================================================
// BUTTONS
// =====================================================
//
//  SCAN   → always triggers a new capture (resets state)
//  UP     → scroll menu UP  /  cycle portion preset forward
//  DOWN   → go back one screen (undo)
//  SELECT → confirm current choice and advance

// ── Flash LED ────────────────────────────────────────────────
#define FLASH_GPIO_NUM 4

// ── Buttons ──────────────────────────────────────────────────
// GPIO 0  = camera XCLK — off limits.
// GPIO 16 = PSRAM — off limits (causes boot loop if used as INPUT).
// GPIO 14 shares with I2C SDA — safe, OLED only writes between events.
#define BUTTON_SCAN   14
#define BUTTON_UP     12
#define BUTTON_DOWN   13   // ← UNDO / back one screen
#define BUTTON_SELECT  2

bool lastScan   = HIGH;
bool lastUp     = HIGH;
bool lastDown   = HIGH;
bool lastSelect = HIGH;



// =====================================================
// CAMERA PINS (AI Thinker ESP32-CAM)
// =====================================================

#define PWDN_GPIO_NUM   32
#define RESET_GPIO_NUM  -1
#define XCLK_GPIO_NUM    0
#define SIOD_GPIO_NUM   26
#define SIOC_GPIO_NUM   27
#define Y9_GPIO_NUM     35
#define Y8_GPIO_NUM     34
#define Y7_GPIO_NUM     39
#define Y6_GPIO_NUM     36
#define Y5_GPIO_NUM     21
#define Y4_GPIO_NUM     19
#define Y3_GPIO_NUM     18
#define Y2_GPIO_NUM      5
#define VSYNC_GPIO_NUM  25
#define HREF_GPIO_NUM   23
#define PCLK_GPIO_NUM   22



// =====================================================
// APP STATE
// =====================================================

enum AppState {
  STATE_IDLE,       // waiting for first scan
  STATE_MENU,       // scrolling through detected food options
  STATE_QUANTITY,   // picking a portion-size preset
  STATE_NUTRITION   // showing nutrition results
};

AppState appState = STATE_IDLE;



// =====================================================
// FOOD / MENU DATA
// =====================================================

String detectedFood  = "";
String options[10];
int    optionCount   = 0;
int    selectedIndex = 0;



// =====================================================
// PORTION PRESETS
// =====================================================

const char*  portionLabels[] = {
  "Small  (0.5x)",
  "Regular (1x) ",   // default
  "Large  (1.5x)",
  "Double  (2x) "
};
const float portionValues[] = { 0.5f, 1.0f, 1.5f, 2.0f };
const int   PORTION_COUNT   = 4;
int         portionIndex    = 1;  // start on Regular



// =====================================================
// SETUP
// =====================================================

void setup() {
  Serial.begin(115200);

  // ── I2C must be started before OLED (SDA=14, SCL=15) ─
  Wire.begin(14, 15);
  display.begin();

  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L2, "NutriScan");
  display.drawStr(0, L3, "Starting...");
  display.sendBuffer();

  // ── Flash LED ────────────────────────────────────────
  pinMode(FLASH_GPIO_NUM, OUTPUT);
  digitalWrite(FLASH_GPIO_NUM, LOW);

  // ── Buttons ──────────────────────────────────────────
  // NOTE: BUTTON_SCAN (GPIO 14) shares I2C SDA — do NOT call
  // pinMode on it, Wire.begin() already owns that pin.
  pinMode(BUTTON_UP,     INPUT_PULLUP);
  pinMode(BUTTON_DOWN,   INPUT_PULLUP);
  pinMode(BUTTON_SELECT, INPUT_PULLUP);

  // ── WiFi ─────────────────────────────────────────────
  WiFi.begin(ssid, password);
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L2, "Connecting WiFi...");
  display.sendBuffer();

  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - wifiStart > 30000) {
      display.clearBuffer();
      display.setFont(u8g2_font_6x10_tr);
      display.drawStr(0, L1, "WiFi Failed!");
      display.drawStr(0, L2, "Check credentials");
      display.sendBuffer();
      Serial.println("WiFi timed out");
      while (true) { delay(1000); }
    }
    delay(500);
    Serial.print(".");
  }

  String ip = WiFi.localIP().toString();
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L1, "WiFi Connected!");
  display.drawStr(0, L2, ip.c_str());
  display.sendBuffer();
  delay(2000);

  // ── Camera (start in JPEG mode, captureAndSend reinits as needed) ─
  camera_config_t config = buildConfig(PIXFORMAT_JPEG, FRAMESIZE_QVGA);
  if (esp_camera_init(&config) != ESP_OK) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L2, "Camera Failed!");
    display.sendBuffer();
    return;
  }

  drawIdleScreen();
}



// =====================================================
// MAIN LOOP
// =====================================================

void loop() {

  // SCAN — always resets and starts a new capture
  if (buttonPressed(BUTTON_SCAN, lastScan)) {
    appState      = STATE_IDLE;
    portionIndex  = 1;
    selectedIndex = 0;
    captureAndSend();
  }

  // UP — scroll menu OR cycle portion preset
  if (buttonPressed(BUTTON_UP, lastUp)) {
    if (appState == STATE_MENU) {
      selectedIndex = (selectedIndex == 0) ? optionCount - 1 : selectedIndex - 1;
      drawMenu();
    } else if (appState == STATE_QUANTITY) {
      portionIndex = (portionIndex + 1) % PORTION_COUNT;
      drawQuantityScreen();
    }
  }

  // DOWN — go back one screen
  if (buttonPressed(BUTTON_DOWN, lastDown)) {
    if (appState == STATE_MENU) {
      appState = STATE_IDLE;
      drawIdleScreen();
    } else if (appState == STATE_QUANTITY) {
      appState = STATE_MENU;
      drawMenu();
    } else if (appState == STATE_NUTRITION) {
      appState = STATE_QUANTITY;
      drawQuantityScreen();
    }
  }

  // SELECT — confirm and advance
  if (buttonPressed(BUTTON_SELECT, lastSelect)) {
    if (appState == STATE_MENU) {
      appState = STATE_QUANTITY;
      drawQuantityScreen();
    } else if (appState == STATE_QUANTITY) {
      showNutritionScreen();
    } else if (appState == STATE_NUTRITION) {
      appState      = STATE_IDLE;
      portionIndex  = 1;
      selectedIndex = 0;
      drawIdleScreen();
    }
  }
}



// =====================================================
// BUTTON HELPER  (falling-edge detect + 60 ms debounce)
// =====================================================

bool buttonPressed(int pin, bool &last) {
  static uint32_t debounceUntil[40] = {};
  uint32_t now = millis();
  bool cur = digitalRead(pin);
  if (last == HIGH && cur == LOW && now >= debounceUntil[pin]) {
    debounceUntil[pin] = now + 60;
    last = cur;
    return true;
  }
  last = cur;
  return false;
}



// =====================================================
// CAMERA CONFIG BUILDER  (mirrors working test sketch)
// =====================================================

camera_config_t buildConfig(pixformat_t format, framesize_t size) {
  camera_config_t c;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer   = LEDC_TIMER_0;
  c.pin_d0       = Y2_GPIO_NUM;
  c.pin_d1       = Y3_GPIO_NUM;
  c.pin_d2       = Y4_GPIO_NUM;
  c.pin_d3       = Y5_GPIO_NUM;
  c.pin_d4       = Y6_GPIO_NUM;
  c.pin_d5       = Y7_GPIO_NUM;
  c.pin_d6       = Y8_GPIO_NUM;
  c.pin_d7       = Y9_GPIO_NUM;
  c.pin_xclk     = XCLK_GPIO_NUM;
  c.pin_pclk     = PCLK_GPIO_NUM;
  c.pin_vsync    = VSYNC_GPIO_NUM;
  c.pin_href     = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn     = PWDN_GPIO_NUM;
  c.pin_reset    = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = format;
  c.frame_size   = size;
  c.jpeg_quality = 10;
  c.fb_count     = 1;
  return c;
}



// =====================================================
// CAPTURE IMAGE + SEND TO SERVER
//
// Step 1 — Grayscale QQVGA → draw live preview on OLED
// Step 2 — JPEG QVGA       → send to AI server
// (same dual-capture approach as the working test sketch)
// =====================================================

void captureAndSend() {

  // ── "Capturing" splash ───────────────────────────
  display.clearBuffer();
  display.setFont(u8g2_font_ncenB14_tr);
  display.drawStr(10, 25, "Capturing");
  display.drawStr(10, 45, "image...");
  display.sendBuffer();

  // ── STEP 1: Grayscale QQVGA for OLED preview ─────
  esp_camera_deinit();
  delay(200);

  camera_config_t grayConfig = buildConfig(PIXFORMAT_GRAYSCALE, FRAMESIZE_QQVGA);
  if (esp_camera_init(&grayConfig) != ESP_OK) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L2, "Camera Error!");
    display.sendBuffer();
    return;
  }
  delay(300);

  // Discard stale frames so we get a fresh one
  for (int i = 0; i < 3; i++) {
    camera_fb_t *stale = esp_camera_fb_get();
    if (stale) esp_camera_fb_return(stale);
    delay(50);
  }

  // Flash ON → capture grayscale → Flash OFF
  digitalWrite(FLASH_GPIO_NUM, HIGH);
  delay(150);
  camera_fb_t *fb = esp_camera_fb_get();
  digitalWrite(FLASH_GPIO_NUM, LOW);

  if (fb) {
    // Draw pixel-by-pixel onto the 128×64 OLED
    display.clearBuffer();
    for (int y = 0; y < 64; y++) {
      for (int x = 0; x < 128; x++) {
        int camX  = x * fb->width  / 128;
        int camY  = y * fb->height / 64;
        uint8_t px = fb->buf[camY * fb->width + camX];
        if (px > 128) display.drawPixel(x, y);
      }
    }
    display.sendBuffer();
    esp_camera_fb_return(fb);
  }

  // ── STEP 2: JPEG QVGA for AI server ──────────────
  esp_camera_deinit();
  delay(200);

  camera_config_t jpegConfig = buildConfig(PIXFORMAT_JPEG, FRAMESIZE_QVGA);
  if (esp_camera_init(&jpegConfig) != ESP_OK) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L2, "Camera Error!");
    display.sendBuffer();
    return;
  }
  delay(300);

  // Discard stale frames
  for (int i = 0; i < 3; i++) {
    camera_fb_t *stale = esp_camera_fb_get();
    if (stale) esp_camera_fb_return(stale);
    delay(50);
  }

  // Flash ON → capture JPEG → Flash OFF
  digitalWrite(FLASH_GPIO_NUM, HIGH);
  delay(150);
  fb = esp_camera_fb_get();
  digitalWrite(FLASH_GPIO_NUM, LOW);

  if (!fb) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L2, "Capture Failed!");
    display.sendBuffer();
    return;
  }

  // Send JPEG to AI server
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L2, "Sending to server");
  display.drawStr(0, L3, "please wait...");
  display.sendBuffer();

  HTTPClient http;
  http.begin(serverUrl);
  http.addHeader("Content-Type", "image/jpeg");
  int code = http.POST(fb->buf, fb->len);
  esp_camera_fb_return(fb);

  if (code == 200) {
    processServerResponse(http.getString());
  } else {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L1, "Server Error:");
    display.drawStr(0, L2, String(code).c_str());
    display.sendBuffer();
  }

  http.end();
}



// =====================================================
// PROCESS SERVER RESPONSE
// =====================================================

void processServerResponse(String data) {
  if (data.startsWith("ERROR")) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L1, "Not Recognized");
    display.drawStr(0, L2, "Try again");
    display.sendBuffer();
    return;
  }

  int p1 = data.indexOf('|');
  int p2 = (p1 != -1) ? data.indexOf('|', p1 + 1) : -1;

  if (p1 == -1 || p2 == -1) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L2, "Bad Response");
    display.sendBuffer();
    return;
  }

  detectedFood = data.substring(0, p1);
  parseOptions(data.substring(p2 + 1));
}



// =====================================================
// PARSE OPTIONS  →  enters STATE_MENU
// =====================================================

void parseOptions(String data) {
  optionCount   = 0;
  selectedIndex = 0;
  int start = 0;

  while (optionCount < 10) {
    int comma = data.indexOf(',', start);
    if (comma == -1) {
      options[optionCount++] = data.substring(start);
      break;
    }
    options[optionCount++] = data.substring(start, comma);
    start = comma + 1;
  }

  appState = STATE_MENU;
  drawMenu();
}



// =====================================================
// IDLE SCREEN
// =====================================================

void drawIdleScreen() {
  display.clearBuffer();
  display.setFont(u8g2_font_ncenB14_tr);
  display.drawStr(5, 20, "NutriScan");
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L3, "Press SCAN to start");
  display.drawStr(0, L4, "DOWN = go back");
  display.sendBuffer();
}



// =====================================================
// MENU SCREEN
// UP wraps around.  SELECT confirms.  DOWN backs out.
// =====================================================

void drawMenu() {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);

  // Header: food name
  display.drawStr(0, L1, detectedFood.c_str());

  // List options — up to 4 visible lines
  int lineY = L2;
  for (int i = 0; i < optionCount && lineY <= L5; i++, lineY += 12) {
    String row = (i == selectedIndex ? "> " : "  ") + options[i];
    display.drawStr(0, lineY, row.c_str());
  }

  display.sendBuffer();
}



// =====================================================
// QUANTITY SCREEN
// UP cycles presets.  SELECT confirms.  DOWN goes back.
// =====================================================

void drawQuantityScreen() {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);

  display.drawStr(0, L1, "Portion Size");
  display.drawStr(0, L2, options[selectedIndex].c_str());

  int lineY = L3;
  for (int i = 0; i < PORTION_COUNT && lineY <= L5; i++, lineY += 11) {
    String row = (i == portionIndex ? "> " : "  ");
    row += portionLabels[i];
    display.drawStr(0, lineY, row.c_str());
  }

  display.sendBuffer();
}



// =====================================================
// FETCH + DISPLAY NUTRITION
// =====================================================

void showNutritionScreen() {
  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);
  display.drawStr(0, L2, "Loading...");
  display.sendBuffer();

  HTTPClient http;
  String nutritionUrl = String(serverUrl);
  nutritionUrl.replace("/upload_hardware", "/get_nutrition");

  http.begin(nutritionUrl);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String postData =
      "product=" + detectedFood +
      "&option=" + options[selectedIndex] +
      "&quantity=" + String(portionValues[portionIndex]);

  int code = http.POST(postData);

  if (code == 200) {
    parseNutrition(http.getString());
    appState = STATE_NUTRITION;
  } else {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L1, "Nutrition Err:");
    String err = String(code);
    display.drawStr(0, L2, err.c_str());
    display.sendBuffer();
  }

  http.end();
}



// =====================================================
// PARSE + DISPLAY NUTRITION DATA
// Format from server: calories|protein|sugar|fat
// =====================================================

void parseNutrition(String data) {
  int p1 = data.indexOf('|');
  int p2 = (p1 != -1) ? data.indexOf('|', p1 + 1) : -1;
  int p3 = (p2 != -1) ? data.indexOf('|', p2 + 1) : -1;

  if (p1 == -1 || p2 == -1 || p3 == -1) {
    display.clearBuffer();
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(0, L1, "Bad nutrition");
    display.drawStr(0, L2, "data from server");
    display.sendBuffer();
    return;
  }

  String calories = data.substring(0, p1);
  String protein  = data.substring(p1 + 1, p2);
  String sugar    = data.substring(p2 + 1, p3);
  String fat      = data.substring(p3 + 1);

  display.clearBuffer();
  display.setFont(u8g2_font_6x10_tr);

  // Header: food + portion label
  String header = detectedFood + "  " + portionLabels[portionIndex];
  display.drawStr(0, L1, header.c_str());

  // Nutrition values
  display.drawStr(0, L2, ("Cal: "     + calories).c_str());
  display.drawStr(0, L3, ("Protein: " + protein).c_str());
  display.drawStr(0, L4, ("Sugar: "   + sugar).c_str());
  display.drawStr(0, L5, ("Fat: "     + fat).c_str());

  display.sendBuffer();
}
