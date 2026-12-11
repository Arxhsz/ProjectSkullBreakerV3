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
enum class View { Devices, Activity, Companies, Analyzer, Signal, Services, Filter };
constexpr const char *TITLES[] = {"Nearby advertisers", "Advertisement monitor",
    "Vendor summary", "BLE analyzer", "Signal distribution", "Advertised services",
    "Company ID filter"};
View view = View::Devices;
int sel = 0, top = 0, companyCount = 0, listCount = 0;
uint16_t activeCompany = BLE_NO_COMPANY;
uint16_t companyIds[BLE_DEVICE_LIMIT];
int filteredDevices[BLE_DEVICE_LIMIT];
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
  sel = top = companyCount = listCount = 0;
  activeCompany = BLE_NO_COMPANY;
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
  const BleAdvertiser &d = bleAdvertiserAt(view == View::Filter ? filteredDevices[i] : i);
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
  char maxRate[18];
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
  kit::header("Vendor summary", "Advertised Company ID or public MAC");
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

void drawAnalyzer() {
  const auto &totals = bleSurveyTotals();
  int connectable = 0, random = 0, named = 0, company = 0, service = 0;
  const int count = bleAdvertiserCount();
  for (int i = 0; i < count; ++i) {
    const auto &d = bleAdvertiserAt(i);
    connectable += d.connectable;
    random += bleAdvertiserIsRandom(d);
    named += d.name[0] != 0;
    company += d.company != BLE_NO_COMPANY;
    service += d.serviceWidth != 0;
  }
  kit::header("BLE analyzer", "Advertisement mix  |  hold knob to clear");
  const char *const labels[] = {"Reports", "Addresses", "Random addresses",
      "Public addresses", "Connectable", "Named", "Company ID present",
      "Service present", "Queue drops"};
  const unsigned long counts[] = {totals.reports, (unsigned long)count, (unsigned long)random,
      (unsigned long)(count - random), (unsigned long)connectable, (unsigned long)named,
      (unsigned long)company, (unsigned long)service, totals.dropped};
  char values[9][28];
  for (int i = 0; i < 9; ++i) snprintf(values[i], sizeof values[i], "%lu", counts[i]);
  kit::infoTable(kit::contentTop(), labels, values, 9, 0);
  kit::footer(nullptr, nullptr, true);
}

void drawSignal() {
  const int lowerBounds[] = {-100, -89, -79, -69, -59};
  const char *const labels[] = {"-90 and below", "-89 to -80", "-79 to -70",
      "-69 to -60", "-59 and above"};
  int counts[5]{};
  int scale = 1;
  int observed = 0;
  const uint32_t now = millis();
  for (int i = 0; i < bleAdvertiserCount(); ++i) {
    const auto &d = bleAdvertiserAt(i);
    if (d.rssi == 127 || now - d.lastSeen > 10000) continue;
    int bucket = 4;
    while (bucket > 0 && d.rssi < lowerBounds[bucket]) --bucket;
    scale = max(scale, ++counts[bucket]);
    ++observed;
  }
  char subtitle[48];
  snprintf(subtitle, sizeof subtitle, "%d addresses over the last 10 s", observed);
  kit::header("Signal distribution", subtitle);
  const auto &p = kit::pal();
  const int content = kit::contentTop();
  constexpr int barWidth = W - 50;
  for (int i = 0; i < 5; ++i) {
    const int y = content + 10 + i * 58;
    char count[12];
    snprintf(count, sizeof count, "%d", counts[i]);
    rd::text(kit::fBody(), 25, y, labels[i], p.text);
    rd::textRight(FONT_MONO, W - 25, y, count, p.text);
    rd::fillRoundRect(25, y + 27, barWidth, 8, 4, p.line);
    if (counts[i]) rd::fillRoundRect(25, y + 27, barWidth * counts[i] / scale, 8, 4, kit::ink());
  }
  kit::footer(nullptr, nullptr, true);
}

void serviceRow(int i, kit::Row &row) {
  const auto &d = bleAdvertiserAt(filteredDevices[i]);
  static char address[18], service[16];
  wifiFormatBssid(d.address, address);
  row.label = d.name[0] ? d.name : address;
  row.sub = advertiserVendor(d);
  if (d.serviceWidth == 16) snprintf(service, sizeof service, "0x%04X", static_cast<unsigned>(d.service));
  else snprintf(service, sizeof service, "%u-bit UUID", static_cast<unsigned>(d.serviceWidth));
  row.subValue = service;
  row.trail = kit::TR_CHEVRON;
}

void companyIdRow(int i, kit::Row &row) {
  static char id[12];
  snprintf(id, sizeof id, "0x%04X", static_cast<unsigned>(companyIds[i]));
  row.label = bleCompanyName(companyIds[i]);
  row.sub = id;
  if (!row.label) row.label = "Unknown company";
  row.trail = kit::TR_CHEVRON;
}

void drawFiltered() {
  if (details) { drawDevice(); return; }
  listCount = 0;
  const bool services = view == View::Services;
  const bool companyPicker = !services && activeCompany == BLE_NO_COMPANY;
  for (int i = 0; i < bleAdvertiserCount(); ++i) {
    const auto &d = bleAdvertiserAt(i);
    if (companyPicker) {
      if (d.company != BLE_NO_COMPANY &&
          std::find(companyIds, companyIds + listCount, d.company) == companyIds + listCount)
        companyIds[listCount++] = d.company;
    } else if (services ? d.serviceWidth != 0 : d.company == activeCompany) {
      filteredDevices[listCount++] = i;
    }
  }
  const char *title = TITLES[static_cast<int>(view)];
  const char *sub = services ? "One service UUID per address" : "Advertised companies";
  if (!services && !companyPicker) sub = bleCompanyName(activeCompany);
  kit::header(title, sub ? sub : "Matching advertisers");
  if (listCount) {
    sel = constrain(sel, 0, listCount - 1);
    kit::list(sel, top, listCount, companyPicker ? companyIdRow : services ? serviceRow : deviceRow);
  } else {
    kit::message(ICON_BLUETOOTH, "Listening",
                 services ? "Waiting for service UUIDs" : "Waiting for company IDs", kit::ink());
  }
  kit::footer(listCount ? "move" : nullptr,
              listCount ? (companyPicker ? "filter" : "details") : nullptr, true);
}

void draw() {
  const bool ready = bleSurveyStatus() == BleSurveyStatus::Listening;
  const bool emptyList = (view == View::Devices || view == View::Companies) &&
                         !details && !bleAdvertiserCount();
  if (!ready || emptyList) {
    const bool failed = bleSurveyStatus() == BleSurveyStatus::Failed;
    kit::header(TITLES[static_cast<int>(view)], "Receive-only");
    kit::message(ICON_BLUETOOTH, failed ? "Bluetooth unavailable" : "Listening",
                 failed ? "Press BOOT and reopen" : "Waiting for advertisements", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  switch (view) {
    case View::Devices: drawDevices(); break;
    case View::Activity: drawActivity(); break;
    case View::Companies: drawCompanies(); break;
    case View::Analyzer: drawAnalyzer(); break;
    case View::Signal: drawSignal(); break;
    case View::Services:
    case View::Filter: drawFiltered(); break;
  }
}

void move(int steps) {
  if (details) return;
  int count = listCount;
  if (view == View::Devices) count = bleAdvertiserCount();
  if (view == View::Companies) count = companyCount;
  sel = constrain(sel + steps, 0, max(0, count - 1));
}
void select() {
  if (details || bleSurveyStatus() != BleSurveyStatus::Listening) return;
  if (view == View::Devices) {
    if (sel >= bleAdvertiserCount()) return;
    selected = bleAdvertiserAt(sel);
  } else {
    if (sel >= listCount) return;
    if (view == View::Filter && activeCompany == BLE_NO_COMPANY) {
      activeCompany = companyIds[sel];
      sel = top = listCount = 0;
      return;
    }
    selected = bleAdvertiserAt(filteredDevices[sel]);
  }
  details = true;
}
bool back() {
  if (details) {
    details = false;
    return true;
  }
  if (activeCompany == BLE_NO_COMPANY) return false;
  activeCompany = BLE_NO_COMPANY;
  sel = top = listCount = 0;
  return true;
}
bool awake() { return true; }
void hold(int which) {
  if (which != 0 || details || bleSurveyStatus() != BleSurveyStatus::Listening) return;
  bleSurveyReset();
  sel = top = companyCount = listCount = 0;
  activeCompany = BLE_NO_COMPANY;
  uiToast("BLE observations cleared");
}
}

const AppSpec BLE_DEVICES_APP = {[] { enter(View::Devices); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_ACTIVITY_APP = {[] { enter(View::Activity); }, bleSurveyStop, draw, tick, nullptr, nullptr, nullptr, awake, hold};
const AppSpec BLE_COMPANIES_APP = {[] { enter(View::Companies); }, bleSurveyStop, draw, tick, move, nullptr, nullptr, awake, hold};
const AppSpec BLE_ANALYZER_APP = {[] { enter(View::Analyzer); }, bleSurveyStop, draw, tick, nullptr, nullptr, nullptr, awake, hold};
const AppSpec BLE_SIGNAL_APP = {[] { enter(View::Signal); }, bleSurveyStop, draw, tick, nullptr, nullptr, nullptr, awake, hold};
const AppSpec BLE_SERVICES_APP = {[] { enter(View::Services); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_FILTER_APP = {[] { enter(View::Filter); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
