// Project Skull Breaker v3 — display + microSD + encoder + NeoPixel.
//
// SD history: the card never answered because MOSI was wired to the
// breakout's D1 pad (SDIO-only) instead of SI. Fixed 2026-12-10; the raw
// CMD0 probe now returns 0x01. Wire SD by the board's own labels:
//   3V->3.3V, GND->GND, CLK->GPIO12, SI(CMD)->GPIO11, SO(D0)->GPIO13,
//   CS(D3)->GPIO9. Leave D1, DAT2, DET unconnected.
// The raw probe is kept only as a fallback diagnostic when SD.begin() fails.
//
// Display, SD, and (later) the 3 NRF24L01 radios all share ONE physical
// SPI bus (SCK/MOSI/MISO), each with its own CS pin -- see Arduino_HWSPI
// usage below and its is_shared_interface flag.

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Arduino_GFX_Library.h>
#include <ESP32Encoder.h>
#include <Adafruit_NeoPixel.h>
#include "pins.h"
#include "ui.h"

// ---- Display (ST7796 family, 320x480), shared SPI bus ----
// NOTE: Arduino_HWSPI::begin() calls SPI.begin(sck, miso, mosi) on the
// SHARED global SPI object -- so even though the display itself has no
// MISO wire, we must still pass the bus's real MISO pin here (it's what
// the SD card reads data back on). Passing GFX_NOT_DEFINED here would
// leave the shared bus's MISO unconfigured.
Arduino_DataBus *bus = new Arduino_HWSPI(
    PIN_TFT_DC, PIN_TFT_CS,
    PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO,
    &SPI, true /* is_shared_interface: let SD/radios use the same bus */);

Arduino_GFX *gfx = new Arduino_ST7796(
    bus, PIN_TFT_RST, /*rotation*/ 0, /*ips*/ true, /*width*/ 320, /*height*/ 480);

// ---- Rotary encoder -> UI input events ----
ESP32Encoder encoder;
int64_t lastEncoderCount = 0;
constexpr int ENC_COUNTS_PER_STEP = 2; // half-quad = 2 counts per detent; was 1 (moved on half a click)
constexpr int ENC_DIRECTION = 1;       // set to -1 if turning right moves UP the list
constexpr uint32_t BTN_DEBOUNCE_MS = 30;
bool displayOk = false;

// ---- Backlight dimming (PWM on PIN_TFT_BL) ----
constexpr int BL_PWM_FREQ_HZ = 5000;
constexpr int BL_PWM_RESOLUTION_BITS = 8;
int brightness = 255;

// ---- Onboard NeoPixel (single RGB LED on PIN_NEOPIXEL) ----
// Tied to the same brightness value as the backlight: turning the
// encoder dims/brightens both together. Fixed white color for now --
// ask if a specific color is wanted instead.
Adafruit_NeoPixel onboardPixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

void updateOnboardPixel() {
  onboardPixel.setBrightness(brightness); // 0-255, same scale as backlight
  onboardPixel.setPixelColor(0, onboardPixel.Color(255, 255, 255));
  onboardPixel.show();
}

// Used by the UI's Brightness screen (declared in ui.h).
constexpr int BRIGHTNESS_MIN = 8; // never fully black, or the menu can't be seen
int getBrightness() { return brightness; }
void setBrightness(int value) {
  if (value < BRIGHTNESS_MIN) value = BRIGHTNESS_MIN;
  if (value > 255) value = 255;
  brightness = value;
  ledcWrite(PIN_TFT_BL, brightness);
  updateOnboardPixel();
}

// ---- SD card state ----
bool sdMounted = false;
bool sdFileTestOk = false;
uint8_t sdProbeResponse = 0xFF; // only filled in if SD.begin() fails
String sdTypeName = "NONE";
uint64_t sdSizeMB = 0;

void setupBacklight() {
  ledcAttach(PIN_TFT_BL, BL_PWM_FREQ_HZ, BL_PWM_RESOLUTION_BITS);
  ledcWrite(PIN_TFT_BL, brightness);
  Serial.println("Backlight: PWM dimming attached on PIN_TFT_BL.");
}

void setupDisplay() {
  Serial.print("Display: gfx->begin()... ");
  if (!gfx->begin()) {
    Serial.println("FAILED. Check SCL/SDA/CS/DC/RST wiring.");
    return;
  }
  Serial.println("OK.");
  displayOk = true;

  gfx->fillScreen(RGB565_BLACK);
  gfx->setCursor(10, 10);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setTextSize(3);
  gfx->println("SKULL");
  gfx->setCursor(10, 50);
  gfx->println("BREAKER");
  gfx->setTextSize(2);
  gfx->setCursor(10, 100);
  gfx->println("v3 bring-up test");
}

// Raw SD-over-SPI CMD0 probe, bypassing the SD library entirely.
void probeSdRaw() {
  Serial.printf("SD raw probe: CS=GPIO%d SCK=GPIO%d MOSI=GPIO%d MISO=GPIO%d\n",
                PIN_SD_CS, PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO);

  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);

  // SPI.begin() was already called by the display's Arduino_HWSPI bus
  // (with the correct shared pins) during gfx->begin() above -- calling
  // it again here is a safe no-op (see SPIClass::begin() source: it
  // returns immediately if already initialized).
  SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));

  // 80+ clock pulses with CS high: required card power-up sequence.
  digitalWrite(PIN_SD_CS, HIGH);
  for (int i = 0; i < 10; i++) SPI.transfer(0xFF);

  // CMD0 (GO_IDLE_STATE), arg 0, valid CRC 0x95.
  digitalWrite(PIN_SD_CS, LOW);
  SPI.transfer(0x40 | 0);
  SPI.transfer(0x00);
  SPI.transfer(0x00);
  SPI.transfer(0x00);
  SPI.transfer(0x00);
  SPI.transfer(0x95);

  uint8_t r1 = 0xFF;
  for (int i = 0; i < 10; i++) {
    r1 = SPI.transfer(0xFF);
    if (r1 != 0xFF) break;
  }
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.transfer(0xFF);
  SPI.endTransaction();

  sdProbeResponse = r1;
  Serial.printf("SD raw probe response: 0x%02X -> %s\n", r1,
                r1 == 0x01 ? "card answers (wiring OK, problem is format/library)"
                           : "no answer (check wiring by board labels)");
}

// Mount the card with the real SD library, then prove read+write works.
void setupSD() {
  Serial.printf("SD: mounting (CS=GPIO%d)... ", PIN_SD_CS);
  sdMounted = SD.begin(PIN_SD_CS, SPI, 4000000);
  if (!sdMounted) {
    Serial.print("failed at 4 MHz, retrying at 1 MHz... ");
    sdMounted = SD.begin(PIN_SD_CS, SPI, 1000000);
  }
  if (!sdMounted) {
    Serial.println("FAILED.");
    probeSdRaw(); // tells wiring problem apart from format problem
    return;
  }
  Serial.println("OK.");

  switch (SD.cardType()) {
    case CARD_MMC:  sdTypeName = "MMC";  break;
    case CARD_SD:   sdTypeName = "SDSC"; break;
    case CARD_SDHC: sdTypeName = "SDHC"; break;
    default:        sdTypeName = "UNKNOWN"; break;
  }
  sdSizeMB = SD.cardSize() / (1024ULL * 1024ULL);
  Serial.printf("SD: type %s, %llu MB\n", sdTypeName.c_str(), sdSizeMB);

  // Write a file, read it back, compare.
  const char *path = "/skullbreaker_test.txt";
  const char *payload = "Skull Breaker v3 SD test OK";
  File f = SD.open(path, FILE_WRITE);
  if (f) {
    f.print(payload);
    f.close();
    f = SD.open(path, FILE_READ);
    if (f) {
      String readBack = f.readString();
      f.close();
      sdFileTestOk = (readBack == payload);
    }
  }
  Serial.printf("SD: write/read test %s\n", sdFileTestOk ? "PASSED" : "FAILED");

  Serial.println("SD: files in root:");
  File root = SD.open("/");
  for (File e = root.openNextFile(); e; e = root.openNextFile()) {
    Serial.printf("  %s%s  %u bytes\n", e.name(), e.isDirectory() ? "/" : "", (unsigned)e.size());
    e.close();
  }
  root.close();
}

void setupEncoder() {
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder.attachHalfQuad(PIN_ENC_A, PIN_ENC_B);
  encoder.setFilter(500); // must come after attach, see note in history
  encoder.setCount(0);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  Serial.println("Encoder: attached (A/B quadrature + push button, filtered).");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("Project Skull Breaker v3 — display + SD + encoder + NeoPixel");

  setupBacklight();
  setupDisplay();

  Serial.printf("PSRAM: found=%d size=%u\n", psramFound(), (unsigned)ESP.getPsramSize());
  setupSD();
  setupEncoder();

  onboardPixel.begin();
  updateOnboardPixel();
  Serial.println("Onboard NeoPixel: attached, tied to backlight brightness.");

  if (gfx) {
    gfx->setTextSize(2);
    gfx->setCursor(10, 140);
    if (sdMounted) {
      gfx->setTextColor(RGB565_GREEN);
      gfx->println("SD: MOUNTED");
      gfx->setCursor(10, 165);
      gfx->setTextColor(RGB565_WHITE);
      gfx->printf("%s  %llu MB\n", sdTypeName.c_str(), sdSizeMB);
      gfx->setCursor(10, 190);
      gfx->setTextColor(sdFileTestOk ? RGB565_GREEN : RGB565_RED);
      gfx->println(sdFileTestOk ? "write/read: PASS" : "write/read: FAIL");
    } else {
      gfx->setTextColor(RGB565_RED);
      gfx->println("SD: MOUNT FAIL");
      gfx->setCursor(10, 165);
      gfx->setTextColor(RGB565_WHITE);
      gfx->printf("probe byte: 0x%02X\n", sdProbeResponse);
      gfx->setCursor(10, 190);
      gfx->println(sdProbeResponse == 0x01 ? "card OK - format FAT32" : "check wiring");
    }
  }

  // Leave the boot/SD summary up briefly, then hand the screen to the menu UI.
  if (displayOk) {
    delay(1500);
    uiSetSdStatus(sdMounted);
    uiBegin(gfx);
  }
  Serial.println("Setup complete. Menu UI running.");
}

// Turn knob counts into one Next/Prev event per detent.
InputEvent pollEncoder() {
  int64_t diff = encoder.getCount() - lastEncoderCount;
  if (diff >= ENC_COUNTS_PER_STEP) {
    lastEncoderCount += ENC_COUNTS_PER_STEP;
    return ENC_DIRECTION > 0 ? InputEvent::Next : InputEvent::Prev;
  }
  if (diff <= -ENC_COUNTS_PER_STEP) {
    lastEncoderCount -= ENC_COUNTS_PER_STEP;
    return ENC_DIRECTION > 0 ? InputEvent::Prev : InputEvent::Next;
  }
  return InputEvent::None;
}

// Debounced active-low button: returns true once per press.
struct Button {
  uint8_t pin;
  bool lastRaw = HIGH;
  bool stable = HIGH;
  uint32_t lastChange = 0;
  explicit Button(uint8_t p) : pin(p) {}
  bool pressed() {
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
Button selectBtn(PIN_ENC_SW); // encoder push = Select
Button backBtn(PIN_BOOT_BTN); // onboard BOOT = Back

void loop() {
  InputEvent ev = pollEncoder();
  if (ev == InputEvent::None && selectBtn.pressed()) ev = InputEvent::Select;
  if (ev == InputEvent::None && backBtn.pressed()) ev = InputEvent::Back;
  if (ev != InputEvent::None) {
    static const char *names[] = {"None", "Next", "Prev", "Select", "Back"};
    Serial.printf("UI: %s (encoder count %lld)\n", names[(int)ev], encoder.getCount());
    uiHandle(ev);
  }
}
