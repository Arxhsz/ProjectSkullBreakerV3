#include <Arduino.h>
#include <Wire.h>
#include "fuel_gauge.h"
#include "pins.h"

namespace {
constexpr uint8_t ADDRESS = 0x36, VCELL = 0x02, SOC = 0x04, VERSION = 0x08, CRATE = 0x16;
constexpr uint32_t POLL_MS = 2000;
bool busReady;
bool identified;
bool usbPresent, usbCandidate;
uint32_t usbSince;
uint16_t lastVersion;
uint32_t lastPoll;
FuelReading reading;
uint16_t minMv, maxMv;

bool readRegister(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ADDRESS, uint8_t{2}) != 2)
    return false;
  // Read in separate statements so the MSB is always consumed first.
  const int high = Wire.read();
  const int low = Wire.read();
  if (high < 0 || low < 0) return false;
  value = (high << 8) | low;
  return true;
}

FuelReading sample() {
  if (!busReady) return {};
  uint16_t voltage, soc, rate;
  if (!identified) {
    lastVersion = 0;
    if (!readRegister(VERSION, lastVersion) || (lastVersion & 0xFFF0) != 0x0010) return {};
    identified = true;
  }
  if (!readRegister(VCELL, voltage) || !readRegister(SOC, soc) || !readRegister(CRATE, rate)) {
    identified = false;
    return {};
  }
  const auto mv = static_cast<uint16_t>((static_cast<uint32_t>(voltage) * 5 + 32) / 64);
  if (mv < 2000 || mv > 5000) return {GaugeState::NoReading};
  const int milliRate = static_cast<int16_t>(rate) * 208;
  return {GaugeState::Ready, mv, static_cast<uint8_t>(min(100, (soc + 128) / 256)),
          (milliRate + (milliRate >= 0 ? 50 : -50)) / 100};
}

bool refresh() {
  lastPoll = millis();
  const FuelReading next = sample();
  const bool changed = next.state != reading.state || next.percent != reading.percent ||
      next.millivolts != reading.millivolts || next.rateTenths != reading.rateTenths;
  if (next.state != reading.state)
    Serial.printf("fuel: %s\n", next.state == GaugeState::Ready ? "MAX17048 reading" :
        next.state == GaugeState::NoReading ? "no valid cell reading" : "MAX17048 unavailable");
  if (next.state != GaugeState::Ready) {
    minMv = maxMv = 0;
  } else {
    if (!minMv || next.millivolts < minMv) minMv = next.millivolts;
    if (next.millivolts > maxMv) maxMv = next.millivolts;
  }
  reading = next;
  return changed;
}
}

// The divider drives GPIO39 high on USB power and low when unplugged.
static bool readChargerInput() { return digitalRead(PIN_USB_SENSE) == HIGH; }

uint16_t fuelMinMv() { return minMv; }
uint16_t fuelMaxMv() { return maxMv; }
bool chargerInputPresent() { return usbPresent; }

bool chargerInputChanged() {
  const bool active = readChargerInput();
  if (active != usbCandidate) {
    usbCandidate = active;
    usbSince = millis();
  }
  if (active == usbPresent || millis() - usbSince < 100) return false;
  usbPresent = active;
  return true;
}

void fuelGaugeReport() {
  Serial.printf("fuel: version=0x%04x state=%s mV=%u SOC=%u%% trend=%+.1f%%/h USB-sense=%s\n",
      unsigned(lastVersion), reading.state == GaugeState::Ready ? "ready" :
      reading.state == GaugeState::NoReading ? "invalid" : "unavailable",
      unsigned(reading.millivolts), unsigned(reading.percent), reading.rateTenths / 10.0,
      usbPresent ? "detected" : "undetected");
}

void fuelGaugeBegin() {
  pinMode(PIN_USB_SENSE, INPUT_PULLDOWN);
  usbPresent = usbCandidate = readChargerInput();
  if (!busReady) {
    busReady = Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
    if (busReady) Wire.setTimeOut(20);
  }
  refresh();
  fuelGaugeReport();
}

bool fuelGaugePoll() { return millis() - lastPoll >= POLL_MS && refresh(); }
const FuelReading &fuelGaugeReading() { return reading; }
