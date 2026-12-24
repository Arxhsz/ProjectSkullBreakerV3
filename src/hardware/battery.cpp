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

// Session voltage history for the Battery screen graph. One sample every
// HIST_MS while a valid reading is present, so the ring spans ~1 hour.
constexpr int HIST = 120;
constexpr uint32_t HIST_MS = 30000;
uint16_t histMv[HIST];
int histHead, histCount;
uint32_t lastHistMs;
uint16_t histAt(int i) { return histMv[(histHead - histCount + i + 2 * HIST) % HIST]; }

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
    Serial.printf("fuel: %s\r\n", next.state == GaugeState::Ready ? "MAX17048 reading" :
        next.state == GaugeState::NoReading ? "no valid cell reading" : "MAX17048 unavailable");
  if (next.state != GaugeState::Ready) {
    minMv = maxMv = 0;
  } else {
    if (!minMv || next.millivolts < minMv) minMv = next.millivolts;
    if (next.millivolts > maxMv) maxMv = next.millivolts;
    if (!histCount || millis() - lastHistMs >= HIST_MS) {
      lastHistMs = millis();
      histMv[histHead] = next.millivolts;
      histHead = (histHead + 1) % HIST;
      if (histCount < HIST) ++histCount;
    }
  }
  reading = next;
  return changed;
}
}

// A 20k/20k divider off VBUS (~2.5V) drives GPIO39 high on USB power and low
// when unplugged. Only the logic level matters here, not the exact ratio.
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
  Serial.printf("fuel: version=0x%04x state=%s mV=%u SOC=%u%% trend=%+.1f%%/h USB-sense=%s\r\n",
      unsigned(lastVersion), reading.state == GaugeState::Ready ? "ready" :
      reading.state == GaugeState::NoReading ? "invalid" : "unavailable",
      unsigned(reading.millivolts), unsigned(reading.percent), reading.rateTenths / 10.0,
      usbPresent ? "detected" : "undetected");
}

void fuelGaugeBegin() {
  // Plain INPUT, not INPUT_PULLDOWN: the external 20k/20k divider already holds
  // the pin at GND when USB is unplugged (VBUS = 0). An internal pulldown (~45k)
  // parallels the divider's bottom 20k and drags the "USB present" level from
  // ~2.5V down to ~2.0V -- below the S3's ~2.48V logic-high threshold. With a
  // battery connected the charger sags VBUS further, so USB went undetected
  // until the battery was removed. Dropping the pulldown restores the margin.
  pinMode(PIN_USB_SENSE, INPUT);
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
  char percent[8], volts[16], rate[20], sleep[16];
  snprintf(percent, sizeof percent, "%u%%", static_cast<unsigned>(gauge.percent));
  snprintf(volts, sizeof volts, "%.3f V", gauge.millivolts / 1000.0);
  snprintf(rate, sizeof rate, "%+.1f%%/h", gauge.rateTenths / 10.0);
  if (shownSleep < 0) snprintf(sleep, sizeof sleep, "Off");
  else snprintf(sleep, sizeof sleep, "%d:%02d", shownSleep / 60, shownSleep % 60);
  rd::textCentered(kit::fBig(), rd::W / 2, y + 4, percent, p.text);
  rd::fillRoundRect(26, y + 66, rd::W - 52, 10, 5, p.line);
  const int width = (rd::W - 52) * gauge.percent / 100;
  if (width) rd::fillRoundRect(26, y + 66, width, 10, 5, kit::ink());

  // Session voltage graph.
  const int gx = 26, gy = y + 90, gw = rd::W - 52, gh = 88;
  rd::fillRoundRect(gx, gy, gw, gh, 8, p.surf);
  rd::text(kit::fSmall(), gx + 10, gy + 7, "Voltage \xc2\xb7 session", p.label);
  if (histCount >= 2) {
    uint16_t lo = 0xFFFF, hi = 0;
    for (int i = 0; i < histCount; ++i) { const uint16_t v = histAt(i); lo = min(lo, v); hi = max(hi, v); }
    if (hi < lo + 10) hi = lo + 10; // keep a sane span if the cell is flat
    const int plotT = gy + 28, plotB = gy + gh - 10;
    char hiTxt[10], loTxt[10];
    snprintf(hiTxt, sizeof hiTxt, "%.2f", hi / 1000.0);
    snprintf(loTxt, sizeof loTxt, "%.2f", lo / 1000.0);
    rd::textRight(kit::fSmall(), gx + gw - 10, gy + 7, hiTxt, p.text3);
    rd::textRight(kit::fSmall(), gx + gw - 10, plotB - kit::fSmall().ascent, loTxt, p.text3);
    float px = 0, py = 0;
    for (int i = 0; i < histCount; ++i) {
      const float nx = gx + 10 + float(gw - 20) * (histCount == 1 ? 0.f : float(i) / (histCount - 1));
      const float ny = plotB - float(plotB - plotT) * (histAt(i) - lo) / (hi - lo);
      if (i) rd::line(px, py, nx, ny, kit::ink(), 255, 2);
      px = nx; py = ny;
    }
  } else {
    rd::textCentered(kit::fSmall(), rd::W / 2, gy + gh / 2 - 4, "Collecting history\xe2\x80\xa6", p.text3);
  }

  static const char *const labels[] = {"Cell voltage", "Estimated trend", "Charger USB", "Light sleep in"};
  const char *const values[] = {volts, rate, chargerInputPresent() ? "Connected" : "Disconnected", sleep};
  kit::infoTable(gy + gh + 10, labels, values, 4, 0);
  kit::footer(nullptr, nullptr, true);
}
}

const AppSpec BATTERY_APP = {nullptr, nullptr, draw, tick, nullptr, nullptr, nullptr, nullptr};
