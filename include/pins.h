// Project Skull Breaker v3 — pin map
//
// Board: ESP32-S3-N16R8 (16MB flash, 8MB octal PSRAM)
// Hardware confirmed from the user's AliExpress order history:
//   - ESP32-S3-N16R8 dev board (Innovation IC Module Store)
//   - 3.5" SPI TFT, ST7789V/ST7796S driver family, 320x480 @ 3.5"
//     (Great BOBOT Store listing: "2.4 2.8 3.2 3.5 Inch SPI TFT LCD
//     Display ST7789V ST7796S ... with 3.3V/5V PCB Adapter")
//   - MAX17048 battery fuel-gauge module (I2C/STEMMA QT, same order
//     as the TFT — this is NOT the rotary encoder, see STATUS.md)
//   - 3x EByte E01-2G4M27D (NRF24L01+ PA/LNA, SPI)
//   - Adafruit 4682 microSD breakout (SPI)
//   - 2x TPS63802 buck-boost modules (power only, no GPIO)
//   - Rotary encoder: user has one already, exact model not yet in the
//     order history we could read. Pin assignment below assumes a
//     standard EC11-style mechanical encoder (A, B, SW, GND, VCC).
//     Update this comment once the exact part is confirmed.
//
// Design decision: the TFT, the microSD card, and all three NRF24L01
// radios share ONE physical SPI bus (SCK/MOSI/MISO). This is standard
// practice — each device gets its own CS (and the NRF24 modules also
// their own CE) pin, and SPI.beginTransaction() per-library call swaps
// clock speed/mode per device automatically. Never assert two CS/CSN
// pins at once. See README/STATUS for the longer explanation.
//
// Pins avoided on purpose (ESP32-S3-N16R8):
//   GPIO 0, 3          - strapping pins (boot mode)
//   GPIO 19, 20        - native USB D-/D+
//   GPIO 26-37         - used internally by octal PSRAM + flash on N16R8
//   GPIO 43, 44        - UART0 TX/RX (serial console / flashing)
//   GPIO 45, 46        - strapping, input-only

#pragma once

// ---- Shared SPI bus (TFT + microSD + all NRF24 radios) ----
#define PIN_SPI_SCK      12
#define PIN_SPI_MOSI     11
#define PIN_SPI_MISO     13

// ---- 3.5" TFT (ST7789V/ST7796S family) ----
#define PIN_TFT_CS        10
#define PIN_TFT_DC        14   // data/command
#define PIN_TFT_RST       21
#define PIN_TFT_BL        47   // PWM backlight; tie to 3.3V instead if the adapter has no BL pin

// ---- microSD (Adafruit 4682, SPI mode) ----
// NOTE: originally GPIO48, moved to GPIO9. GPIO48 is the onboard
// NeoPixel (addressable RGB LED) data pin on this board -- confirmed
// by the user. Testing showed SD still failed identically whether CS
// was on 48 or a different free pin, so the NeoPixel wasn't the actual
// cause of the SD failure (that's still being debugged separately) --
// but there's no reason to keep SD's CS sharing a pin with an onboard
// peripheral once we know about it, so it's been moved permanently.
#define PIN_SD_CS          9

// ---- Rotary encoder (EC11-style: A, B, push-button) ----
#define PIN_ENC_A          1
#define PIN_ENC_B          2
#define PIN_ENC_SW        17   // INPUT_PULLUP, active low — UI "select"

// ---- Onboard BOOT button — UI "back" ----
// GPIO0 is a strapping pin: holding it during reset enters download mode,
// which is normal. After boot it's a plain input (board has a pull-up).
#define PIN_BOOT_BTN       0

// ---- NRF24L01+ PA/LNA radio #1 ----
#define PIN_NRF1_CE        4
#define PIN_NRF1_CSN       5

// ---- NRF24L01+ PA/LNA radio #2 ----
#define PIN_NRF2_CE        6
#define PIN_NRF2_CSN       7

// ---- NRF24L01+ PA/LNA radio #3 ----
#define PIN_NRF3_CE       15
#define PIN_NRF3_CSN      16

// ---- MAX17048 battery fuel gauge (I2C, STEMMA QT) ----
#define PIN_I2C_SDA        8
#define PIN_I2C_SCL       18
#define PIN_USB_SENSE     39 // Optional isolated open collector, active low. Never apply VBUS.

// ---- Onboard NeoPixel (addressable RGB LED, confirmed present on this board) ----
#define PIN_NEOPIXEL      48
