// Project Skull Breaker v3 — display bring-up test.
//
// Goal right now: just prove the ST7789V/ST7796S 3.5" SPI TFT is wired
// correctly by filling it with colors and drawing text. No other
// modules (encoder/SD/radios) wired in yet.

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include "pins.h"

// Shared SPI bus, no MISO wired from the display (write-only panel).
Arduino_DataBus *bus = new Arduino_ESP32SPI(
    PIN_TFT_DC, PIN_TFT_CS,
    PIN_SPI_SCK, PIN_SPI_MOSI, GFX_NOT_DEFINED /* MISO */);

// 3.5" panel, 320x480, ST7796 driver family.
// If colors look inverted/wrong, flip the `ips` bool (4th arg) first —
// that's the most common thing to need adjusting on these boards.
Arduino_GFX *gfx = new Arduino_ST7796(
    bus, PIN_TFT_RST, /*rotation*/ 0, /*ips*/ true, /*width*/ 320, /*height*/ 480);

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("Project Skull Breaker v3 — display bring-up test");

  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH); // backlight on

  Serial.print("Calling gfx->begin()... ");
  if (!gfx->begin()) {
    Serial.println("FAILED. Check wiring (SCL/SDA/RST/DC/CS/BL) against include/pins.h.");
  } else {
    Serial.println("OK.");
  }

  gfx->fillScreen(RGB565_BLACK);
  delay(300);
  gfx->fillScreen(RGB565_RED);
  delay(300);
  gfx->fillScreen(RGB565_GREEN);
  delay(300);
  gfx->fillScreen(RGB565_BLUE);
  delay(300);
  gfx->fillScreen(RGB565_BLACK);

  gfx->setCursor(10, 10);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setTextSize(3);
  gfx->println("SKULL");
  gfx->setCursor(10, 50);
  gfx->println("BREAKER");
  gfx->setTextSize(2);
  gfx->setCursor(10, 100);
  gfx->println("v3 display test");

  Serial.println("If the screen is still blank: check BL (backlight) is wired and HIGH,");
  Serial.println("check 3.3V/GND, then re-check SCL/SDA/CS/DC/RST one at a time.");
}

void loop() {
  static uint32_t lastBeat = 0;
  if (millis() - lastBeat >= 2000) {
    lastBeat = millis();
    Serial.println("alive...");
  }
}
