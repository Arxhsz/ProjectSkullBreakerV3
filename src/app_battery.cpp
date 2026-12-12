#include "apps.h"
#include "fuel_gauge.h"
#include "ui_kit.h"
#include <stdio.h>

namespace {
void draw() {
  const auto &gauge = fuelGaugeReading();
  kit::header("Battery", chargerInputPresent() ? "Charger USB connected" : "MAX17048 fuel gauge");
  if (gauge.state != GaugeState::Ready) {
    kit::message(ICON_BATTERY, gauge.state == GaugeState::NoReading ? "Cell reading unavailable" :
        "Gauge unavailable", "Check cell and I2C connections", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }

  const auto &p = kit::pal();
  const int y = kit::contentTop();
  char percent[8], volts[16], rate[20];
  snprintf(percent, sizeof percent, "%u%%", static_cast<unsigned>(gauge.percent));
  snprintf(volts, sizeof volts, "%.2f V", gauge.millivolts / 1000.0);
  snprintf(rate, sizeof rate, "%+.1f%%/h", gauge.rateTenths / 10.0);
  rd::textCentered(kit::fBig(), rd::W / 2, y + 22, percent, p.text);
  rd::fillRoundRect(26, y + 92, rd::W - 52, 10, 5, p.line);
  const int width = (rd::W - 52) * gauge.percent / 100;
  if (width) rd::fillRoundRect(26, y + 92, width, 10, 5, kit::ink());
  static const char *const labels[] = {"Cell voltage", "Estimated charge trend", "Charger USB"};
  const char *const values[] = {volts, rate, chargerInputPresent() ? "Detected" : "Undetected"};
  kit::infoTable(y + 122, labels, values, 3, 0);
  kit::footer(nullptr, nullptr, true);
}
}

const AppSpec BATTERY_APP = {nullptr, nullptr, draw, nullptr, nullptr, nullptr, nullptr, nullptr};
