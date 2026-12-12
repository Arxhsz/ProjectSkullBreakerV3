#include "apps.h"
#include "ui.h"
#include "fuel_gauge.h"
#include "ui_kit.h"
#include <stdio.h>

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
