// Project Skull Breaker v3 — display + microSD + rotary encoder bring-up.
//
// Display, SD card, and (later) the 3 NRF24L01 radios all share ONE
// physical SPI bus (SCK/MOSI/MISO), each with its own CS pin. To do that
// safely we use ONE shared `SPIClass` (the standard Arduino `SPI` object)
// initialized once, and hand it to both Arduino_GFX (via Arduino_HWSPI,
// not the raw low-level Arduino_ESP32SPI bus — that class owns the
// peripheral itself and doesn't coordinate with anything else) and to
// the SD library. Each device still gets its own CS pin; only one
// device is ever "selected" at a time.

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Arduino_GFX_Library.h>
#include <ESP32Encoder.h>
#include "pins.h"

// ---- Display (ST7796 family, 320x480), shared SPI bus ----
// NOTE: Arduino_HWSPI::begin() calls SPI.begin(sck, miso, mosi) on the
// SHARED global SPI object — so even though the display itself has no
// MISO wire, we must still pass the bus's real MISO pin here (it's what
// the SD card and, later, the radios read data back on). Passing
// GFX_NOT_DEFINED here would leave the shared bus's MISO unconfigured
// and break the SD card.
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

// ---- SD card ----
bool sdReady = false;

// ---- Backlight dimming (PWM on PIN_TFT_BL) ----
// LEDC = the ESP32's hardware PWM peripheral. Any GPIO can drive it, no
// extra components needed to dim an LED backlight this way.
constexpr int BL_PWM_FREQ_HZ = 5000;  // above audible range, avoids whine
constexpr int BL_PWM_RESOLUTION_BITS = 8; // duty cycle 0-255
int brightness = 255; // start at full brightness

void setupBacklight() {
  // ledcAttach(pin, freq, resolution) is the Arduino-ESP32 core 3.x API —
  // it claims a free LEDC channel for this pin automatically.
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

void setupSD() {
  Serial.printf("SD card: using CS=GPIO%d, SCK=GPIO%d, MOSI=GPIO%d, MISO=GPIO%d\n",
                PIN_SD_CS, PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO);

  // First try at the library default speed (~4MHz). Long breadboard
  // leads on a shared bus are a common reason this fails even with
  // otherwise-correct wiring, so fall back to a much slower, more
  // tolerant speed before giving up.
  Serial.print("SD card: SD.begin() at default speed... ");
  sdReady = SD.begin(PIN_SD_CS, SPI);
  if (!sdReady) {
    Serial.println("failed.");
    Serial.print("SD card: retrying at 400kHz (breadboard-safe speed)... ");
    SD.end();
    delay(100);
    sdReady = SD.begin(PIN_SD_CS, SPI, 400000);
  }

  if (!sdReady) {
    Serial.println("FAILED at both speeds.");
    Serial.println("Checklist: card fully seated? CS/DI/DO not swapped?");
    Serial.println("3V and GND both actually connected (check with a meter");
    Serial.println("if possible)? Card formatted FAT32 and <=32GB? Try a");
    Serial.println("different known-good card.");
    return;
  }
  Serial.println("OK.");

  uint8_t cardType = SD.cardType();
  if (cardType == CARD_NONE) {
    Serial.println("SD: no card detected.");
    sdReady = false;
    return;
  }
  const char *typeName =
      cardType == CARD_MMC ? "MMC" : cardType == CARD_SD ? "SDSC" : cardType == CARD_SDHC ? "SDHC" : "UNKNOWN";
  uint64_t sizeMB = SD.cardSize() / (1024 * 1024);
  Serial.printf("SD: card type %s, size %llu MB\n", typeName, sizeMB);
}

void setupEncoder() {
  ESP32Encoder::useInternalWeakPullResistors = puType::up;
  encoder.attachHalfQuad(PIN_ENC_A, PIN_ENC_B);
  // attachHalfQuad() already applies its own default glitch filter
  // (250 APB clock cycles) internally once the PCNT unit exists — calling
  // setFilter() *before* attach (as an earlier version of this file did)
  // throws a PCNT driver error because the unit isn't allocated yet.
  // Bump it a bit above the library default for extra contact-bounce
  // margin on a cheap EC11 encoder; must come after attach.
  encoder.setFilter(500);
  encoder.setCount(0);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  Serial.println("Encoder: attached (A/B quadrature + push button, filtered).");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("Project Skull Breaker v3 — display + SD + encoder bring-up");

  setupBacklight();
  setupDisplay();
  setupSD();
  setupEncoder();

  if (gfx) {
    gfx->setTextSize(2);
    gfx->setCursor(10, 140);
    gfx->setTextColor(sdReady ? RGB565_GREEN : RGB565_RED);
    gfx->println(sdReady ? "SD: OK" : "SD: FAIL");
  }

  Serial.println("Setup complete. Turn the encoder / press its button; watch Serial.");
}

void loop() {
  int64_t count = encoder.getCount();
  if (count != lastEncoderCount) {
    int64_t delta = count - lastEncoderCount;
    Serial.printf("Encoder count: %lld (delta %lld)\n", count, delta);

    // Increment brightness by the step instead of scaling the absolute
    // count — scaling (count * N) turns any contact-bounce burst into a
    // huge jump (that's what caused "one click -> instant black"). Also
    // clamp the per-event step so even a bad bounce burst can't swing
    // brightness by more than a small amount at once.
    if (delta > 8) delta = 8;
    if (delta < -8) delta = -8;
    brightness += (int)delta;
    if (brightness < 0) brightness = 0;
    if (brightness > 255) brightness = 255;
    ledcWrite(PIN_TFT_BL, brightness);
    Serial.printf("Backlight brightness: %d/255\n", brightness);

    lastEncoderCount = count;
  }

  bool buttonState = digitalRead(PIN_ENC_SW);
  if (buttonState != lastButtonState) {
    if (buttonState == LOW) {
      Serial.println("Encoder button: PRESSED");
    } else {
      Serial.println("Encoder button: released");
    }
    lastButtonState = buttonState;
  }

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat >= 5000) {
    lastBeat = millis();
    Serial.println("alive...");
  }
}
