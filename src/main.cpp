// Project Skull Breaker v3 — firmware entry point.
//
// Boot: settings -> display -> splash (2 loops + final) -> boot screen with
// REAL init results (PSRAM, display, SD, input, settings) -> menu UI.
//
// Hardware notes:
// - Display, SD and (later) the 3 NRF24L01 radios share ONE SPI bus, each
//   with its own CS. Arduino_HWSPI with is_shared_interface=true.
// - SD wiring by the breakout's own labels (Adafruit 4682):
//   3V->3.3V, GND->GND, CLK->GPIO12, SI(CMD)->GPIO11, SO(D0)->GPIO13,
//   CS(D3)->GPIO9. Leave D1, DAT2, DET unconnected.
// - Controls: knob turn = move, knob press = select, BOOT (GPIO0) = back.
//
// Serial debug commands (115200 baud; see tools/devscreen.py):
//   n / p / e / b  -> next / prev / select / back
//   s              -> dump the panel contents (screenshot)
//   a              -> capture the splash loop frame by frame + boot screen
//   r              -> replay the intro
//   B              -> switch serial to 921600 baud until reset (faster dumps)

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Arduino_GFX_Library.h>
#include <ESP32Encoder.h>
#include <Adafruit_NeoPixel.h>
#include "pins.h"
#include "render.h"
#include "settings.h"
#include "splash.h"
#include "ui.h"

// ---- Display (ST7796, 320x480), shared SPI bus ----
// Arduino_HWSPI::begin() calls SPI.begin(sck, miso, mosi) on the shared SPI
// object, so pass the bus's real MISO even though the panel has none.
Arduino_DataBus *bus = new Arduino_HWSPI(
    PIN_TFT_DC, PIN_TFT_CS,
    PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO,
    &SPI, true /* is_shared_interface */);
Arduino_GFX *gfx = new Arduino_ST7796(
    // ips=false: with ips=true the user's panel showed inverted colors (2026-12-10).
    bus, PIN_TFT_RST, /*rotation*/ 0, /*ips*/ false, /*width*/ 320, /*height*/ 480);

// ---- Input ----
ESP32Encoder encoder;
int64_t lastEncoderCount = 0;
constexpr int ENC_COUNTS_PER_STEP = 2; // half-quad = 2 counts per detent
constexpr int ENC_DIRECTION = 1;       // set to -1 if turning right moves UP
constexpr uint32_t BTN_DEBOUNCE_MS = 30;

// ---- Backlight + onboard NeoPixel ----
constexpr int BL_PWM_FREQ_HZ = 5000;
constexpr int BL_PWM_RESOLUTION_BITS = 8;
constexpr int BRIGHTNESS_MIN = 8; // never fully black, or the UI can't be seen
Adafruit_NeoPixel onboardPixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// NeoPixel shows the active theme color, at the backlight's brightness.
void ledRefresh() {
  uint32_t c = THEMES[settings.theme].rgb;
  onboardPixel.setBrightness(settings.brightness);
  onboardPixel.setPixelColor(0, onboardPixel.Color((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
  onboardPixel.show();
}

int getBrightness() { return settings.brightness; }
void setBrightness(int value) {
  if (value < BRIGHTNESS_MIN) value = BRIGHTNESS_MIN;
  if (value > 255) value = 255;
  settings.brightness = value; // saved when leaving the Brightness screen
  ledcWrite(PIN_TFT_BL, value);
  ledRefresh();
}

// ---- SD ----
bool sdMounted = false;
char sdDesc[32] = "not mounted";

// Raw CMD0 probe: 0x01 = card answers (so it's a format issue), 0xFF = no
// answer (wiring). Only used when SD.begin() fails.
uint8_t probeSdRaw() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  for (int i = 0; i < 10; i++) SPI.transfer(0xFF); // 80 clocks, CS high
  digitalWrite(PIN_SD_CS, LOW);
  const uint8_t cmd0[] = {0x40, 0, 0, 0, 0, 0x95};
  for (uint8_t b : cmd0) SPI.transfer(b);
  uint8_t r1 = 0xFF;
  for (int i = 0; i < 10 && r1 == 0xFF; i++) r1 = SPI.transfer(0xFF);
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.transfer(0xFF);
  SPI.endTransaction();
  return r1;
}

void setupSD() {
  sdMounted = SD.begin(PIN_SD_CS, SPI, 4000000) || SD.begin(PIN_SD_CS, SPI, 1000000);
  if (!sdMounted) {
    uint8_t r1 = probeSdRaw();
    snprintf(sdDesc, sizeof sdDesc, r1 == 0x01 ? "card not FAT32" : "no card / wiring");
    Serial.printf("SD: mount failed, raw probe 0x%02X\n", r1);
    return;
  }
  const char *type = "SD";
  switch (SD.cardType()) {
    case CARD_MMC: type = "MMC"; break;
    case CARD_SD: type = "SDSC"; break;
    case CARD_SDHC: type = "SDHC"; break;
    default: break;
  }
  float gb = SD.cardSize() / (1024.f * 1024.f * 1024.f);
  snprintf(sdDesc, sizeof sdDesc, "%s %.1f GB", type, gb);
  Serial.printf("SD: mounted, %s\n", sdDesc);
}

// ---- Buttons ----
struct Button {
  uint8_t pin;
  bool lastRaw = HIGH, stable = HIGH;
  uint32_t lastChange = 0;
  explicit Button(uint8_t p) : pin(p) {}
  bool pressed() { // true once per press, debounced, active low
    bool raw = digitalRead(pin);
    uint32_t now = millis();
    if (raw != lastRaw) {
      lastRaw = raw;
      lastChange = now;
    }
    if (now - lastChange >= BTN_DEBOUNCE_MS && raw != stable) {
      stable = raw;
      return stable == LOW;
    }
    return false;
  }
};
Button selectBtn(PIN_ENC_SW); // knob press = select
Button backBtn(PIN_BOOT_BTN); // onboard BOOT = back

void setupInput() {
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder.attachHalfQuad(PIN_ENC_A, PIN_ENC_B);
  encoder.setFilter(500); // must come after attach
  encoder.setCount(0);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
}

// ---- Intro ----
void runIntro(bool withInit) {
  splashPlay();
  bootScreenBegin();
  char buf[32];
  snprintf(buf, sizeof buf, "%u MB", (unsigned)(ESP.getPsramSize() >> 20));
  bootLine("PSRAM", buf, true);
  delay(110);
  bootLine("Display", "ST7796 320x480", true);
  delay(110);
  if (withInit) setupSD();
  bootLine("SD card", sdDesc, sdMounted);
  delay(110);
  if (withInit) setupInput();
  bootLine("Input", "knob + BOOT", true);
  delay(110);
  snprintf(buf, sizeof buf, "%s", THEMES[settings.theme].name);
  bootLine("Theme", buf, true);
  delay(700);
}

// ---- Serial debug ----
void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'n': uiMove(1); break;
      case 'p': uiMove(-1); break;
      case 'e': uiSelect(); break;
      case 'b': uiBack(); break;
      case 's':
        uiTick();
        rd::dump(Serial, false, 0, 0, rd::W, rd::H);
        break;
      case 'a':
        for (uint32_t t = 0; t <= SPLASH_TOTAL_MS; t += 40) {
          splashRender(t);
          rd::dump(Serial, true, 0, 0, rd::W, rd::H);
        }
        bootRenderAll();
        rd::dump(Serial, true, 0, 0, rd::W, rd::H);
        Serial.print("\nDONE\n");
        uiInvalidate();
        break;
      case 'r':
        runIntro(false);
        uiInvalidate();
        break;
      case 'B':
        Serial.flush();
        Serial.updateBaudRate(921600);
        break;
      default: break;
    }
  }
}

void fatal(const char *msg) {
  Serial.println(msg);
  gfx->fillScreen(RGB565_BLACK);
  gfx->setTextColor(RGB565_RED);
  gfx->setTextSize(2);
  gfx->setCursor(10, 10);
  gfx->println(msg);
  for (;;) delay(1000);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nProject Skull Breaker v3");

  settingsLoad();
  ledcAttach(PIN_TFT_BL, BL_PWM_FREQ_HZ, BL_PWM_RESOLUTION_BITS);
  ledcWrite(PIN_TFT_BL, 0); // dark until the first frame is ready
  onboardPixel.begin();

  if (!gfx->begin()) {
    Serial.println("Display init FAILED. Check SCL/SDA/CS/DC/RST wiring.");
    for (;;) delay(1000);
  }
  if (!psramFound() || !rd::begin(gfx)) fatal("PSRAM framebuffer alloc failed");

  rd::clear(rd::hex(0x0A0B0D));
  rd::flushAll();
  setBrightness(settings.brightness);

  runIntro(true);

  uiSetSdInfo(sdMounted, sdDesc);
  uiBegin();
  uiTick();
  Serial.println("Menu UI running.");
}

void loop() {
  // Knob: apply all detents since last loop, then render once.
  int64_t count = encoder.getCount();
  int steps = (int)((count - lastEncoderCount) / ENC_COUNTS_PER_STEP);
  if (steps) {
    lastEncoderCount += (int64_t)steps * ENC_COUNTS_PER_STEP;
    Serial.printf("knob: count %lld -> %d step(s)\n", count, steps);
    uiMove(steps * ENC_DIRECTION);
  }
  if (selectBtn.pressed()) {
    Serial.println("knob press: select");
    uiSelect();
  }
  if (backBtn.pressed()) {
    Serial.println("BOOT: back");
    uiBack();
  }
  handleSerial();
  uiTick();
}
