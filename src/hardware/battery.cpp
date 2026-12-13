#include <Arduino.h>
#include <Wire.h>
#include "fuel_gauge.h"
#include "pins.h"
#include "apps.h"
#include "ui.h"
#include "ui_kit.h"
#include <stdio.h>

// MAX17048 readings and charger state.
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

// Battery screen.
namespace {
int shownSleep = -1;
bool tick() { return sleepRemainingSeconds() != shownSleep; }

void draw() {
  shownSleep = sleepRemainingSeconds();
  const auto &gauge = fuelGaugeReading();
  kit::header("Battery", "MAX17048  /  3.7 V nominal");
  if (gauge.state != GaugeState::Ready) {
    kit::message(ICON_BATTERY, gauge.state == GaugeState::NoReading ? "Cell reading unavailable" :
        "Gauge unavailable", "Check cell and I2C connections", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }

  const auto &p = kit::pal();
  const int y = kit::contentTop();
  char percent[8], volts[16], rate[20], low[16], high[16], sleep[16];
  snprintf(percent, sizeof percent, "%u%%", static_cast<unsigned>(gauge.percent));
  snprintf(volts, sizeof volts, "%.3f V", gauge.millivolts / 1000.0);
  snprintf(rate, sizeof rate, "%+.1f%%/h", gauge.rateTenths / 10.0);
  snprintf(low, sizeof low, "%.3f V", fuelMinMv() / 1000.0);
  snprintf(high, sizeof high, "%.3f V", fuelMaxMv() / 1000.0);
  if (shownSleep < 0) snprintf(sleep, sizeof sleep, "Off");
  else snprintf(sleep, sizeof sleep, "%d:%02d", shownSleep / 60, shownSleep % 60);
  rd::textCentered(kit::fBig(), rd::W / 2, y + 12, percent, p.text);
  rd::fillRoundRect(26, y + 82, rd::W - 52, 10, 5, p.line);
  const int width = (rd::W - 52) * gauge.percent / 100;
  if (width) rd::fillRoundRect(26, y + 82, width, 10, 5, kit::ink());
  static const char *const labels[] = {"Cell voltage", "Session low", "Session high",
                                        "Estimated trend", "Charger USB", "Light sleep in"};
  const char *const values[] = {volts, low, high, rate, chargerInputPresent() ? "Connected" : "Disconnected", sleep};
  kit::infoTable(y + 110, labels, values, 6, 0);
  kit::footer(nullptr, nullptr, true);
}
}

const AppSpec BATTERY_APP = {nullptr, nullptr, draw, tick, nullptr, nullptr, nullptr, nullptr};
