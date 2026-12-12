#include <Arduino.h>
#include <Wire.h>
#include "fuel_gauge.h"
#include "pins.h"

namespace {
constexpr uint8_t ADDRESS = 0x36, VCELL = 0x02, SOC = 0x04, VERSION = 0x08, CRATE = 0x16;
constexpr uint32_t POLL_MS = 2000;
bool busReady;
bool identified;
uint32_t lastPoll;
FuelReading reading;

bool readRegister(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(ADDRESS, uint8_t{2}) != 2)
    return false;
  value = (static_cast<uint16_t>(Wire.read()) << 8) | Wire.read();
  return true;
}

FuelReading sample() {
  if (!busReady) return {};
  uint16_t version, voltage, soc, rate;
  if (!identified) {
    if (!readRegister(VERSION, version) || (version & 0xFFF0) != 0x0010) return {};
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
  reading = next;
  return changed;
}
}

void fuelGaugeBegin() {
  if (!busReady) {
    busReady = Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
    if (busReady) Wire.setTimeOut(20);
  }
  refresh();
}

bool fuelGaugePoll() { return millis() - lastPoll >= POLL_MS && refresh(); }
const FuelReading &fuelGaugeReading() { return reading; }
