#include <Arduino.h>
#include <algorithm>
#include <string.h>
#include "apps.h"
#include "ble_sniff.h"
#include "mac_vendor.h"
#include "ui_kit.h"
#include "wifi_scan.h"

namespace {
using rd::W;
enum class View { Devices, Activity, Companies };
View view = View::Devices;
int sel = 0, top = 0, companyCount = 0;
uint32_t drawnAt = 0;
bool details = false;
BleAdvertiser selected;

struct CompanyCount { const char *name; int count; };
CompanyCount companies[BLE_DEVICE_LIMIT];

const char *advertiserVendor(const BleAdvertiser &d) {
  if (const char *company = bleCompanyName(d.company)) return company;
  return macVendor(d.address, bleAdvertiserIsRandom(d));
}

void enter(View next) {
  view = next;
  sel = top = companyCount = 0;
  details = false;
  drawnAt = millis();
  bleSurveyStart();
}

bool tick() {
  bleSurveyPoll();
  const uint32_t now = millis();
  if (now - drawnAt < 250) return false;
  drawnAt = now;
  return true;
}

void deviceRow(int i, kit::Row &row) {
  const BleAdvertiser &d = bleAdvertiserAt(i);
  static char address[18], stats[32];
  wifiFormatBssid(d.address, address);
  row.label = d.name[0] ? d.name : address;
  row.sub = advertiserVendor(d);
  if (d.rssi == 127) snprintf(stats, sizeof stats, "%lu seen", (unsigned long)d.reports);
  else snprintf(stats, sizeof stats, "%d dBm  |  %lu", d.rssi, (unsigned long)d.reports);
  row.subValue = stats;
  row.bars = d.rssi == 127 ? 0 : wifiBars(d.rssi);
  row.trail = kit::TR_CHEVRON;
}

void drawDevice() {
  if (const BleAdvertiser *current = bleFindAdvertiser(selected.address, selected.addressType))
    selected = *current;
  const BleAdvertiser &d = selected;
  char address[18], companyId[12], signal[24], seen[20], reports[16], service[24];
  wifiFormatBssid(d.address, address);
  kit::header(d.name[0] ? d.name : address, "BLE advertisement details");
  const char *company = bleCompanyName(d.company);
  snprintf(companyId, sizeof companyId, "0x%04X", static_cast<unsigned>(d.company));
  if (d.rssi == 127) snprintf(signal, sizeof signal, "Unavailable");
  else snprintf(signal, sizeof signal, "%d / %d dBm", d.rssi, d.peakRssi);
  snprintf(seen, sizeof seen, "%lu s ago", (unsigned long)((millis() - d.lastSeen) / 1000));
  snprintf(reports, sizeof reports, "%lu", (unsigned long)d.reports);
  if (d.serviceWidth == 16) snprintf(service, sizeof service, "0x%04X", static_cast<unsigned>(d.service));
  else if (d.serviceWidth) snprintf(service, sizeof service, "%u-bit UUID", static_cast<unsigned>(d.serviceWidth));
  else snprintf(service, sizeof service, "Not advertised");
  static const char *const keys[] = {"Address", "Address type", "Advertiser", "MAC vendor",
      "RSSI / peak", "Last seen", "Reports", "First service", "Connectable"};
  const bool random = bleAdvertiserIsRandom(d);
  const char *const values[] = {address, random ? "Random" : "Public",
      company ? company : d.company == BLE_NO_COMPANY ? "Not advertised" : companyId,
      macVendor(d.address, random), signal, seen, reports, service, d.connectable ? "Yes" : "No"};
  kit::infoTable(kit::contentTop(), keys, values, 9, 2);
  kit::footer(nullptr, nullptr, true);
}

void drawDevices() {
  if (details) { drawDevice(); return; }
  char sub[48];
  snprintf(sub, sizeof sub, "%d seen  |  hold knob to clear", bleAdvertiserCount());
  kit::header("Nearby advertisers", sub);
  sel = constrain(sel, 0, max(0, bleAdvertiserCount() - 1));
  kit::list(sel, top, bleAdvertiserCount(), deviceRow);
  kit::footer("move", "details", true);
}

void drawActivity() {
  const auto &t = bleSurveyTotals();
  const kit::Pal &p = kit::pal();
  kit::header("Advertisement monitor", "Receive-only  |  hold knob to clear");
  const int y = kit::contentTop();
  const unsigned long stats[] = {t.reports, (unsigned long)bleAdvertiserCount(), t.dropped};
  const char *const labels[] = {"Reports", "Addresses", "Queue drops"};
  rd::fillRoundRect(12, y, W - 24, 55, 8, p.surf);
  for (int i = 0; i < 3; ++i) {
    const int cx = 12 + (2 * i + 1) * (W - 24) / 6;
    char value[16];
    snprintf(value, sizeof value, "%lu", stats[i]);
    rd::textCentered(FONT_MONO, cx, y + 8, value, i == 0 ? kit::ink() : p.text);
    rd::textCentered(kit::fSmall(), cx, y + 30, labels[i], p.text2);
  }
  const int chartY = y + 67, chartH = 222;
  rd::fillRoundRect(12, chartY, W - 24, chartH, 8, p.surf);
  rd::strokeRoundRect(12, chartY, W - 24, chartH, 8, 1, p.border);
  rd::text(kit::fBody(), 25, chartY + 12, "Advertisements per second", p.text);
  constexpr int plotX = 25, plotW = W - 50;
  const int plotY = chartY + 48, plotH = chartH - 82;
  int scale = 4;
  for (uint16_t rate : t.rate) scale = max(scale, static_cast<int>(rate));
  for (int i = 0; i <= 4; ++i) rd::fillRect(plotX, plotY + i * plotH / 4, plotW, 1, p.line);
  char maxRate[12];
  snprintf(maxRate, sizeof maxRate, "%d/s max", scale);
  rd::textRight(FONT_MONO, plotX + plotW, chartY + 34, maxRate, p.text3);
  auto valueY = [&](int i) {
    const int rate = t.rate[(t.head + 1 + i) % BLE_RATE_SAMPLES];
    return plotY + plotH - plotH * rate / scale;
  };
  for (int i = 1; i < BLE_RATE_SAMPLES; ++i) {
    const int x0 = plotX + (i - 1) * plotW / (BLE_RATE_SAMPLES - 1);
    const int x1 = plotX + i * plotW / (BLE_RATE_SAMPLES - 1);
    rd::line(x0, valueY(i - 1), x1, valueY(i), kit::ink());
  }
  rd::text(FONT_MONO, plotX, plotY + plotH + 8, "16 s ago", p.text2);
  rd::textRight(FONT_MONO, plotX + plotW, plotY + plotH + 8, "Now", p.text2);
  kit::footer(nullptr, nullptr, true);
}

void companyRow(int i, kit::Row &row) {
  static char count[16];
  row.label = companies[i].name;
  snprintf(count, sizeof count, "%d seen", companies[i].count);
  row.value = count;
}

void drawCompanies() {
  kit::header("BLE manufacturers", "Advertised Company ID or public MAC");
  companyCount = 0;
  for (int i = 0; i < bleAdvertiserCount(); ++i) {
    const char *name = advertiserVendor(bleAdvertiserAt(i));
    int j = 0;
    while (j < companyCount && strcmp(companies[j].name, name) != 0) ++j;
    if (j == companyCount) companies[companyCount++] = {name, 0};
    ++companies[j].count;
  }
  std::sort(companies, companies + companyCount, [](const CompanyCount &a, const CompanyCount &b) {
    return a.count == b.count ? strcmp(a.name, b.name) < 0 : a.count > b.count;
  });
  sel = constrain(sel, 0, max(0, companyCount - 1));
  kit::list(sel, top, companyCount, companyRow);
  kit::footer("move", nullptr, true);
}

void draw() {
  const bool ready = bleSurveyStatus() == BleSurveyStatus::Listening;
  if (!ready || (view != View::Activity && !details && !bleAdvertiserCount())) {
    const bool failed = bleSurveyStatus() == BleSurveyStatus::Failed;
    kit::header(view == View::Activity ? "Advertisement monitor" :
                view == View::Companies ? "BLE manufacturers" : "Nearby advertisers", "Receive-only");
    kit::message(ICON_BLUETOOTH, failed ? "Bluetooth unavailable" : "Listening",
                 failed ? "Press BOOT and reopen" : "Waiting for advertisements", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  switch (view) {
    case View::Devices: drawDevices(); break;
    case View::Activity: drawActivity(); break;
    case View::Companies: drawCompanies(); break;
  }
}

void move(int steps) {
  if (details || view == View::Activity) return;
  const int count = view == View::Devices ? bleAdvertiserCount() : companyCount;
  sel = constrain(sel + steps, 0, max(0, count - 1));
}
void select() {
  if (view != View::Devices || details || sel >= bleAdvertiserCount()) return;
  selected = bleAdvertiserAt(sel);
  details = true;
}
bool back() {
  if (!details) return false;
  details = false;
  return true;
}
bool awake() { return true; }
void hold(int which) {
  if (which != 0 || details || bleSurveyStatus() != BleSurveyStatus::Listening) return;
  bleSurveyReset();
  sel = top = companyCount = 0;
  uiToast("BLE observations cleared");
}
}

const AppSpec BLE_DEVICES_APP = {[] { enter(View::Devices); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_ACTIVITY_APP = {[] { enter(View::Activity); }, bleSurveyStop, draw, tick, nullptr, nullptr, nullptr, awake, hold};
const AppSpec BLE_COMPANIES_APP = {[] { enter(View::Companies); }, bleSurveyStop, draw, tick, move, nullptr, nullptr, awake, hold};
