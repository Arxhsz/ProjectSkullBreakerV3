// TEMPORARY SD-ONLY ISOLATION TEST.
// Display/encoder code removed on purpose to rule out any bus-sharing
// interaction while debugging the SD card. The full version (display +
// SD + encoder + backlight) is committed in git history — restore it
// with `git checkout HEAD -- src/main.cpp` once SD is sorted out, or
// ask whichever AI session is working on this to restore it for you.

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "pins.h"

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("=== SD CARD ISOLATION TEST (no display/encoder code) ===");
  Serial.printf("CS=GPIO%d  SCK=GPIO%d  MOSI=GPIO%d  MISO=GPIO%d\n",
                PIN_SD_CS, PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO);

  // Explicitly init SPI with our pins before touching SD at all.
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SD_CS);
  delay(100);

  Serial.print("SD.begin() at default speed... ");
  bool ok = SD.begin(PIN_SD_CS, SPI);
  if (!ok) {
    Serial.println("failed.");
    Serial.print("Retrying at 400kHz... ");
    SD.end();
    delay(200);
    ok = SD.begin(PIN_SD_CS, SPI, 400000);
  }

  if (!ok) {
    Serial.println("FAILED at both speeds, even fully isolated.");
    Serial.println("This means it's the SD board/wiring itself, not bus");
    Serial.println("sharing with the display. Double-check (with a meter");
    Serial.println("if you have one): CS really on GPIO48, CLK on GPIO12,");
    Serial.println("DI(MOSI) on GPIO11, DO(MISO) on GPIO13, 3V and GND both");
    Serial.println("actually making contact. If all of that checks out,");
    Serial.println("the breakout board itself may be dead.");
    return;
  }

  Serial.println("OK!");
  uint8_t cardType = SD.cardType();
  if (cardType == CARD_NONE) {
    Serial.println("...but no card detected (CARD_NONE). Is it seated?");
    return;
  }
  const char *typeName =
      cardType == CARD_MMC ? "MMC" : cardType == CARD_SD ? "SDSC" : cardType == CARD_SDHC ? "SDHC" : "UNKNOWN";
  uint64_t sizeMB = SD.cardSize() / (1024 * 1024);
  Serial.printf("Card type: %s, size: %llu MB\n", typeName, sizeMB);
}

void loop() {
  delay(5000);
  Serial.println("isolation test alive...");
}
