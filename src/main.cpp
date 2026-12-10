// Project Skull Breaker v3 — display + microSD (raw SPI probe) + encoder.
//
// SD DEBUGGING STATUS: the Arduino SD library consistently fails to
// init the card (all speeds, 3 different known-good cards, fully
// isolated from the display). A raw CMD0 (GO_IDLE_STATE) SPI probe,
// bypassing the SD library entirely, got back 0xFF (no response at all)
// -- meaning this is a real electrical issue, most likely the MISO/DO
// line (GPIO13) not actually making contact, since it's the one wire in
// this whole build that's never been proven to work (the display has no
// MISO wire; CS was already swapped to a different pin and still
// failed). Next physical step: reseat the SD breakout fully and/or
// replace the DO->GPIO13 jumper wire, then re-run this probe.
//
// Display, SD, and (later) the 3 NRF24L01 radios all share ONE physical
// SPI bus (SCK/MOSI/MISO), each with its own CS pin -- see Arduino_HWSPI
// usage below and its is_shared_interface flag.

#include <Arduino.h>
#include <SPI.h>
#include <Arduino_GFX_Library.h>
#include <ESP32Encoder.h>
#include <Adafruit_NeoPixel.h>
#include "pins.h"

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

// ---- Rotary encoder ----
ESP32Encoder encoder;
int64_t lastEncoderCount = 0;
bool lastButtonState = HIGH;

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

// ---- SD: raw SPI probe result (no SD library involved) ----
bool sdCardResponded = false;
uint8_t sdProbeResponse = 0xFF;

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
  sdCardResponded = (r1 == 0x01);

  Serial.printf("SD raw probe response: 0x%02X -> %s\n", r1,
                sdCardResponded ? "CARD RESPONDED (wiring OK)" : "NO/BAD RESPONSE");
}

void setupEncoder() {
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder.attachHalfQuad(PIN_ENC_A, PIN_ENC_B);
  encoder.setFilter(500); // must come after attach, see note in history
  encoder.setCount(0);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  Serial.println("Encoder: attached (A/B quadrature + push button, filtered).");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("Project Skull Breaker v3 — display + SD raw probe + encoder");

  setupBacklight();
  setupDisplay();
  probeSdRaw();
  setupEncoder();

  onboardPixel.begin();
  updateOnboardPixel();
  Serial.println("Onboard NeoPixel: attached, tied to backlight brightness.");

  if (gfx) {
    gfx->setTextSize(2);
    gfx->setCursor(10, 140);
    gfx->setTextColor(sdCardResponded ? RGB565_GREEN : RGB565_RED);
    gfx->print("SD PROBE: ");
    gfx->println(sdCardResponded ? "OK (0x01)" : "FAIL");
    gfx->setTextSize(1);
    gfx->setCursor(10, 165);
    gfx->setTextColor(RGB565_WHITE);
    gfx->printf("raw response byte: 0x%02X\n", sdProbeResponse);
  }

  Serial.println("Setup complete. Turn the encoder / press its button; watch Serial.");
}

void loop() {
  int64_t count = encoder.getCount();
  if (count != lastEncoderCount) {
    int64_t delta = count - lastEncoderCount;
    if (delta > 8) delta = 8;
    if (delta < -8) delta = -8;
    brightness += (int)delta;
    if (brightness < 0) brightness = 0;
    if (brightness > 255) brightness = 255;
    ledcWrite(PIN_TFT_BL, brightness);
    updateOnboardPixel();
    Serial.printf("Backlight + NeoPixel brightness: %d/255\n", brightness);
    lastEncoderCount = count;
  }

  bool buttonState = digitalRead(PIN_ENC_SW);
  if (buttonState != lastButtonState) {
    Serial.println(buttonState == LOW ? "Encoder button: PRESSED" : "Encoder button: released");
    lastButtonState = buttonState;
  }

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat >= 5000) {
    lastBeat = millis();
    Serial.println("alive...");
  }
}
