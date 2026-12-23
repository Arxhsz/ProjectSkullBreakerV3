#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <algorithm>
#include <string.h>
#include "apps.h"
#include "ble_sniff.h"
#include "knob_text.h"
#include "mac_vendor.h"
#include "radio_snapshot.h"
#include "ui_kit.h"
#include "wifi_scan.h"

namespace {
using rd::W;
enum class View { Devices, Activity, Companies, Analyzer, Radar, Services, Filter };
constexpr const char *TITLES[] = {"Nearby advertisers", "Advertisement monitor",
    "Vendor summary", "BLE analyzer", "BLE radar", "Advertised services",
    "Company ID filter"};
View view = View::Devices;
int sel = 0, top = 0, companyCount = 0, listCount = 0;
uint16_t activeCompany = BLE_NO_COMPANY;
constexpr int MAX_FAVORITES = 32;
constexpr int RADAR_VISIBLE = 12;
constexpr uint32_t RADAR_FADE_MS = 20000;
uint8_t radarAddress[6], radarAddressType;
bool radarFocused;
uint16_t favorites[MAX_FAVORITES], companyIds[BLE_DEVICE_LIMIT + MAX_FAVORITES];
uint16_t *searchResults;
int searchCount, radarCount;
int radarDevices[RADAR_VISIBLE];
bool editingSearch, editingUuid, analyzerWaterfall;
bool filterOptions, allMatches;
constexpr int COMPANY_COMMANDS = 2;
constexpr int SIGNAL_CHOICES[] = {-127, -90, -80, -70, -60};
constexpr const char *LINK_CHOICES[] = {"Any", "Connectable", "Non-connectable"};
int minimumSignal, linkFilter, serviceFilter;
char query[48], searchText[48];
KnobText searchKeyboard;

int filteredDevices[BLE_DEVICE_LIMIT];
uint32_t drawnAt = 0;
bool details = false;
BleAdvertiser selected;

struct CompanyCount { const char *name; int count; };
CompanyCount companies[BLE_DEVICE_LIMIT];
char companyHeld[64] = ""; // name of the highlighted vendor, held across re-sorts

const char *advertiserVendor(const BleAdvertiser &d) {
  if (const char *company = bleCompanyName(d.company)) return company;
  return macVendor(d.address, bleAdvertiserIsRandom(d));
}

void enter(View next) {
  view = next;
  sel = top = companyCount = listCount = 0;
  companyHeld[0] = 0;
  activeCompany = BLE_NO_COMPANY;
  details = false;
  drawnAt = millis();
  radarCount = searchCount = 0;
  radarFocused = false;
  editingSearch = editingUuid = analyzerWaterfall = filterOptions = allMatches = false;
  minimumSignal = linkFilter = 0;
  serviceFilter = -1;
  query[0] = 0;
  if (view == View::Filter) {
    memset(favorites, 0xFF, sizeof favorites);
    Preferences prefs;
    if (prefs.begin("sb3", true) && prefs.getBytesLength("bleFav") == sizeof favorites)
      prefs.getBytes("bleFav", favorites, sizeof favorites);
  }
  bleSurveyStart(view == View::Analyzer);
}

bool tick() {
  bleSurveyPoll();
  const uint32_t now = millis();
  if (editingSearch || filterOptions || now - drawnAt < 250) return false;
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

float estimatedMeters(const BleAdvertiser &d) {
  return powf(10.f, (-59.f - d.smoothedRssi / 8.f) / 22.f);
}

const char *proximity(float meters) {
  return meters <= 2.f ? "Near" : meters <= 8.f ? "Medium" : "Far";
}

void estimateText(const BleAdvertiser &d, char *out, size_t n) {
  const float distance = estimatedMeters(d);
  if (distance > 30.f) snprintf(out, n, "~30+ m");
  else snprintf(out, n, "~%.1f m", max(0.1f, distance));
}

void drawDevice() {
  if (const BleAdvertiser *current = bleFindAdvertiser(selected.address, selected.addressType))
    selected = *current;
  const BleAdvertiser &d = selected;
  char address[18], companyId[12], signal[24], seen[20], reports[16], service[24], range[16];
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
  if (view == View::Radar) {
    estimateText(d, range, sizeof range);
    static const char *const radarKeys[] = {"Address", "Address type", "Advertiser", "MAC vendor",
        "RSSI / peak", "Last seen", "Reports", "Proximity", "Est. distance"};
    const char *const radarValues[] = {values[0], values[1], values[2], values[3], signal,
        seen, reports, proximity(estimatedMeters(d)), range};
    kit::infoTable(kit::contentTop(), radarKeys, radarValues, 9, 2);
  } else {
    kit::infoTable(kit::contentTop(), keys, values, 9, 2);
  }
  kit::footer(nullptr, nullptr, true);
}

void drawDevices() {
  if (details) { drawDevice(); return; }
  char sub[48];
  snprintf(sub, sizeof sub, "%d seen  |  hold knob to rescan", bleAdvertiserCount());
  kit::header("Nearby advertisers", sub);
  sel = constrain(sel, 0, max(0, bleAdvertiserCount() - 1));
  kit::list(sel, top, bleAdvertiserCount(), deviceRow);
  kit::footer("move", "details", true);
}

void drawActivity() {
  const auto &t = bleSurveyTotals();
  const kit::Pal &p = kit::pal();
  kit::header("Advertisement monitor", "Receive-only  |  hold knob to rescan");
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
  const int rowOff = sel - top;
  std::sort(companies, companies + companyCount, [](const CompanyCount &a, const CompanyCount &b) {
    return a.count == b.count ? strcmp(a.name, b.name) < 0 : a.count > b.count;
  });
  // Keep the highlight on the same vendor across the re-sort.
  if (companyHeld[0]) {
    for (int i = 0; i < companyCount; ++i)
      if (!strcmp(companies[i].name, companyHeld)) {
        sel = i;
        top = constrain(i - rowOff, 0, max(0, companyCount - 1));
        break;
      }
  }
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
  if (analyzerWaterfall) {
    kit::header("BLE analyzer", "RSSI (dBm)  |  32 seconds of history");
    const auto axis = drawWaterfall(bleSurveyWaterfall(), kit::contentTop(),
        kit::contentBottom() - kit::contentTop() - 9, "Signal waterfall", "Waiting for BLE activity");
    const auto &p = kit::pal();
    for (int dbm : {-100, -80, -60, -40, -30}) {
      char label[8];
      snprintf(label, sizeof label, "%d", dbm);
      const int half = rd::textWidth(FONT_MONO, label) / 2;
      rd::textCentered(FONT_MONO, constrain(axis.x + (dbm + 100) * (axis.width - 1) / 70,
          axis.x + half, axis.x + axis.width - half), axis.y, label, p.text2);
    }
    kit::footer(nullptr, "summary", true);
    return;
  }
  kit::header("BLE analyzer", "Advertisement mix  |  Hold BOOT to save");
  const char *const labels[] = {"Reports", "Addresses", "Random addresses",
      "Public addresses", "Connectable", "Named", "Company ID present",
      "Service present", "Queue drops"};
  const unsigned long counts[] = {totals.reports, (unsigned long)count, (unsigned long)random,
      (unsigned long)(count - random), (unsigned long)connectable, (unsigned long)named,
      (unsigned long)company, (unsigned long)service, totals.dropped};
  char values[9][28];
  for (int i = 0; i < 9; ++i) snprintf(values[i], sizeof values[i], "%lu", counts[i]);
  kit::infoTable(kit::contentTop(), labels, values, 9, 0);
  kit::footer(nullptr, "waterfall", true);
}

float radarRadius(float meters) {
  return 94 * (log10f(constrain(meters, 0.5f, 30.f)) + 0.30103f) / 1.77815f;
}

void rememberRadarFocus(const BleAdvertiser &d) {
  memcpy(radarAddress, d.address, sizeof radarAddress);
  radarAddressType = d.addressType;
  radarFocused = true;
}

void drawRadarSignal(const BleAdvertiser &d, int x, int y) {
  const auto &p = kit::pal();
  constexpr int width = 90, height = 39;
  rd::text(kit::fSmall(), x, y - 18, "RSSI  |  24 s", p.text2);
  for (int i = 0; i < 3; ++i) rd::fillRect(x, y + i * height / 2, width, 1, p.border);
  int prevY = 0;
  bool previous = false;
  const int head = bleSignalHistoryHead();
  for (int i = 0; i < BLE_SIGNAL_SAMPLES; ++i) {
    const int dbm = d.signalHistory[(head + 1 + i) % BLE_SIGNAL_SAMPLES];
    const int px = x + i * (width - 1) / (BLE_SIGNAL_SAMPLES - 1);
    const int py = y + (-35 - constrain(dbm, -100, -35)) * height / 65;
    if (dbm != BLE_SIGNAL_MISSING) {
      if (previous) rd::line(x + (i - 1) * (width - 1) / (BLE_SIGNAL_SAMPLES - 1), prevY,
                            px, py, kit::ink());
      else rd::fillCircle(px, py, 1.5f, kit::ink());
    }
    previous = dbm != BLE_SIGNAL_MISSING;
    prevY = py;
  }
}

void drawRadar() {
  if (details) { drawDevice(); return; }
  int recent[BLE_DEVICE_LIMIT], count = 0;
  int focused = -1;
  const uint32_t now = millis();
  for (int i = 0; i < bleAdvertiserCount(); ++i) {
    const auto &d = bleAdvertiserAt(i);
    if (d.rssi == BLE_SIGNAL_MISSING || now - d.lastSignalSeen >= RADAR_FADE_MS) continue;
    recent[count++] = i;
    if (radarFocused && radarAddressType == d.addressType &&
        !memcmp(radarAddress, d.address, sizeof radarAddress)) focused = i;
  }
  std::sort(recent, recent + count, [now](int a, int b) {
    const auto &left = bleAdvertiserAt(a), &right = bleAdvertiserAt(b);
    const bool freshLeft = now - left.lastSignalSeen < 4000, freshRight = now - right.lastSignalSeen < 4000;
    if (freshLeft != freshRight) return freshLeft;
    if (left.smoothedRssi != right.smoothedRssi) return left.smoothedRssi > right.smoothedRssi;
    return a < b;
  });
  radarCount = min(count, RADAR_VISIBLE);
  memcpy(radarDevices, recent, radarCount * sizeof recent[0]);
  sel = 0;
  if (radarCount) {
    const int *position = std::find(radarDevices, radarDevices + radarCount, focused);
    if (position != radarDevices + radarCount) sel = position - radarDevices;
    else if (focused >= 0) {
      sel = radarCount - 1;
      radarDevices[sel] = focused;
    }
    rememberRadarFocus(bleAdvertiserAt(radarDevices[sel]));
  }

  kit::header("BLE radar", "Signal-based proximity  |  no bearing");
  const auto &p = kit::pal();
  const int cx = W / 2, cardY = kit::contentTop(), cy = cardY + 107;
  rd::fillRoundRect(12, cardY, W - 24, 216, 10, p.surf);
  rd::line(cx - 94, cy, cx + 94, cy, p.line);
  rd::line(cx, cy - 94, cx, cy + 94, p.line);
  static const int rings[] = {2, 8, 30};
  static const char *const names[] = {"Near", "Medium", "Far"};
  for (int i = 0; i < 3; ++i) {
    const float radius = radarRadius(rings[i]);
    for (int quadrant = 0; quadrant < 4; ++quadrant)
      rd::arc(cx, cy, radius, 1.3f, quadrant * HALF_PI, (quadrant + 1) * HALF_PI, p.text3, 175);
    rd::text(kit::fSmall(), cx + 6, cy - radius + 2, names[i], p.text2);
  }
  rd::fillCircle(cx, cy, 3, kit::ink());
  for (int step = 1; step <= radarCount; ++step) {
    const int i = (sel + step) % radarCount;
    const auto &d = bleAdvertiserAt(radarDevices[i]);
    uint32_t addressHash = d.addressType;
    for (uint8_t byte : d.address) addressHash = (addressHash * 16777619U) ^ byte;
    // Angular placement only spaces dots. RSSI controls their radius.
    const float theta = (addressHash % 360) * (PI / 180);
    const float radius = max(6.f, radarRadius(estimatedMeters(d)));
    const float x = cx + radius * cosf(theta), y = cy + radius * sinf(theta);
    const uint32_t age = now - d.lastSignalSeen;
    const uint8_t alpha = static_cast<uint8_t>(255 - min<uint32_t>(age, RADAR_FADE_MS) * 190 / RADAR_FADE_MS);
    if (i == sel) rd::fillCircle(x, y, 7.5f, p.text2, alpha);
    rd::fillCircle(x, y, i == sel ? 4.5f : 3.f, kit::ink(), alpha);
  }
  const int y = cardY + 224;
  if (radarCount) {
    const auto &d = bleAdvertiserAt(radarDevices[sel]);
    char address[18], label[40], vendor[45], status[38], strength[20];
    wifiFormatBssid(d.address, address);
    const uint32_t age = (now - d.lastSeen) / 1000;
    if (age) snprintf(status, sizeof status, "%s  |  Seen %lu s ago",
        proximity(estimatedMeters(d)), (unsigned long)age);
    else snprintf(status, sizeof status, "%s  |  Seen now", proximity(estimatedMeters(d)));
    snprintf(strength, sizeof strength, "%d dBm", d.smoothedRssi / 8);
    rd::fillRoundRect(12, y, W - 24, 104, 8, p.surf);
    rd::text(kit::fBody(), 22, y + 6, kit::fit(kit::fBody(), d.name[0] ? d.name : address,
        W - 52, label, sizeof label), p.text);
    rd::text(kit::fSmall(), 22, y + 30, kit::fit(kit::fSmall(), advertiserVendor(d),
        166, vendor, sizeof vendor), p.text2);
    rd::text(kit::fSmall(), 22, y + 52, status, p.text2);
    rd::text(FONT_MONO, 22, y + 73, strength, kit::ink());
    drawRadarSignal(d, 204, y + 51);
  } else rd::text(kit::fBody(), 16, y, "Waiting for advertisers", p.text);
  kit::footer(radarCount ? "device" : nullptr, radarCount ? "details" : nullptr, true);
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

uint16_t shownCompany(int i) {
  return query[0] ? searchResults[i - COMPANY_COMMANDS] : companyIds[i - COMPANY_COMMANDS];
}

void companyIdRow(int i, kit::Row &row) {
  row.trail = kit::TR_CHEVRON;
  if (i == 0) {
    row.label = "Search vendors";
    row.sub = query[0] ? query : "By name or hex company ID";
    return;
  }
  if (i == 1) {
    row.label = "Advertisement filters";
    row.sub = "Signal, connectable and service";
    return;
  }
  const uint16_t company = shownCompany(i);
  static char id[12];
  snprintf(id, sizeof id, "0x%04X", static_cast<unsigned>(company));
  row.label = bleCompanyName(company);
  row.sub = id;
  if (!row.label) row.label = "Unknown company";
  if (std::find(favorites, favorites + MAX_FAVORITES, company) != favorites + MAX_FAVORITES)
    row.subValue = "Favorite";
}

void applySearch() {
  editingSearch = false;
  sel = top = searchCount = 0;
  if (!searchText[0]) { query[0] = 0; return; }
  if (!searchResults) searchResults = static_cast<uint16_t *>(
      heap_caps_malloc(bleCompanyCount() * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!searchResults) { query[0] = 0; uiToast("!Search memory unavailable"); return; }
  snprintf(query, sizeof query, "%s", searchText);
  for (int i = 0; i < bleCompanyCount(); ++i) {
    uint16_t id;
    const char *name = bleCompanyAt(i, id);
    char hex[8];
    snprintf(hex, sizeof hex, "0x%04X", static_cast<unsigned>(id));
    if (strcasestr(name, query) || strcasestr(hex, query)) searchResults[searchCount++] = id;
  }
  sel = searchCount ? COMPANY_COMMANDS : 0;
}

void toggleFavorite(uint16_t company) {
  auto *slot = std::find(favorites, favorites + MAX_FAVORITES, company);
  const bool removing = slot != favorites + MAX_FAVORITES;
  if (!removing) slot = std::find(favorites, favorites + MAX_FAVORITES, BLE_NO_COMPANY);
  if (slot == favorites + MAX_FAVORITES) { uiToast("!Favorites full"); return; }
  *slot = removing ? BLE_NO_COMPANY : company;
  Preferences prefs;
  if (!prefs.begin("sb3", false) || prefs.putBytes("bleFav", favorites, sizeof favorites) != sizeof favorites) {
    *slot = removing ? company : BLE_NO_COMPANY;
    uiToast("!Could not save favorite");
    return;
  }
  uiToast(removing ? "Favorite removed" : "Vendor favorited");
}

void drawCompanyPicker() {
  listCount = COMPANY_COMMANDS;
  if (query[0]) {
    listCount += searchCount;
  } else {
    for (uint16_t company : favorites) if (company != BLE_NO_COMPANY) companyIds[listCount++ - COMPANY_COMMANDS] = company;
    for (int i = 0; i < bleAdvertiserCount(); ++i) {
      const uint16_t company = bleAdvertiserAt(i).company;
      if (company != BLE_NO_COMPANY &&
          std::find(companyIds, companyIds + listCount - COMPANY_COMMANDS, company) == companyIds + listCount - COMPANY_COMMANDS)
        companyIds[listCount++ - COMPANY_COMMANDS] = company;
    }
  }
  kit::header("Company ID filter", query[0] && !searchCount ? "No matching vendors" :
      "Hold knob on a vendor to favorite");
  sel = constrain(sel, 0, listCount - 1);
  kit::list(sel, top, listCount, companyIdRow);
  kit::footer("move", sel >= COMPANY_COMMANDS ? "filter" : sel ? "options" : "search", true);
}

void optionRow(int i, kit::Row &row) {
  static const char *const names[] = {"Minimum signal", "Connectable", "16-bit service UUID", "Show matches"};
  static char value[20];
  row.label = names[i];
  if (i == 0) {
    if (minimumSignal) snprintf(value, sizeof value, "%d dBm", SIGNAL_CHOICES[minimumSignal]);
    else snprintf(value, sizeof value, "Any");
    row.value = value;
  } else if (i == 1) {
    row.value = LINK_CHOICES[linkFilter];
  } else if (i == 2) {
    if (serviceFilter >= 0) snprintf(value, sizeof value, "0x%04X", static_cast<unsigned>(serviceFilter));
    else snprintf(value, sizeof value, "Any");
    row.value = value;
  } else row.trail = kit::TR_CHEVRON;
}

void drawAdvertisementFilters() {
  kit::header("Advertisement filters", "Applies to live matches and company results");
  listCount = 4;
  kit::list(sel, top, listCount, optionRow);
  kit::footer("move", sel < 2 ? "change" : sel == 2 ? "edit" : "open", true);
}

void applyTextFilter() {
  if (!editingUuid) { applySearch(); return; }
  if (searchText[0]) {
    const char *value = searchText;
    if (value[0] == '0' && (value[1] == 'x' || value[1] == 'X')) value += 2;
    char *end = nullptr;
    const unsigned long uuid = strtoul(value, &end, 16);
    if (!value[0] || end == value || *end || strlen(value) > 4 || uuid > UINT16_MAX ||
        strspn(value, "0123456789abcdefABCDEF") != strlen(value)) {
      uiToast("!Enter up to four hex digits");
      return;
    }
    serviceFilter = uuid;
  } else {
    serviceFilter = -1;
  }
  editingUuid = editingSearch = false;
}

void selectFilterOption() {
  switch (sel) {
    case 0: minimumSignal = (minimumSignal + 1) % 5; break;
    case 1: linkFilter = (linkFilter + 1) % 3; break;
    case 2:
      searchText[0] = 0;
      if (serviceFilter >= 0)
        snprintf(searchText, sizeof searchText, "%04X", static_cast<unsigned>(serviceFilter));
      searchKeyboard.begin(searchText, sizeof searchText);
      editingUuid = editingSearch = true;
      break;
    case 3:
      allMatches = true;
      filterOptions = false;
      sel = top = listCount = 0;
      break;
  }
}

bool matchesAdvertisement(const BleAdvertiser &d) {
  if (minimumSignal && (d.rssi == BLE_SIGNAL_MISSING || d.rssi < SIGNAL_CHOICES[minimumSignal]))
    return false;
  if (linkFilter && d.connectable != (linkFilter == 1)) return false;
  if (serviceFilter < 0) return true;
  return std::find(d.services16, d.services16 + d.serviceCount, serviceFilter) != d.services16 + d.serviceCount;
}

void drawFiltered() {
  if (details) { drawDevice(); return; }
  listCount = 0;
  const bool services = view == View::Services;
  if (filterOptions) { drawAdvertisementFilters(); return; }
  if (!services && !allMatches && activeCompany == BLE_NO_COMPANY) { drawCompanyPicker(); return; }
  for (int i = 0; i < bleAdvertiserCount(); ++i) {
    const auto &d = bleAdvertiserAt(i);
    if (services ? d.serviceWidth != 0 : (allMatches || d.company == activeCompany) && matchesAdvertisement(d))
      filteredDevices[listCount++] = i;
  }
  const char *sub = services ? "One service UUID per address" : allMatches ? nullptr : bleCompanyName(activeCompany);
  kit::header(allMatches ? "Matching advertisers" : TITLES[static_cast<int>(view)],
              sub ? sub : "Live advertisement filters");
  if (listCount) {
    sel = constrain(sel, 0, listCount - 1);
    kit::list(sel, top, listCount, services ? serviceRow : deviceRow);
  } else {
    kit::message(ICON_BLUETOOTH, "Listening",
                 services ? "Waiting for service UUIDs" : "Waiting for matching advertisers", kit::ink());
  }
  kit::footer(listCount ? "move" : nullptr,
              listCount ? "details" : nullptr, true);
}

void draw() {
  if (editingSearch) { searchKeyboard.draw(editingUuid ? "16-bit service UUID" : "Search vendors"); return; }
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
    case View::Radar: drawRadar(); break;
    case View::Services:
    case View::Filter: drawFiltered(); break;
  }
}

void move(int steps) {
  if (editingSearch) { searchKeyboard.move(steps); return; }
  if (details) return;
  int count = listCount;
  if (view == View::Radar) count = radarCount;
  if (view == View::Devices) count = bleAdvertiserCount();
  if (view == View::Companies) count = companyCount;
  sel = constrain(sel + steps, 0, max(0, count - 1));
  if (view == View::Radar && radarCount) rememberRadarFocus(bleAdvertiserAt(radarDevices[sel]));
  if (view == View::Companies && sel < companyCount)
    snprintf(companyHeld, sizeof companyHeld, "%s", companies[sel].name);
}
void select() {
  if (editingSearch) { if (searchKeyboard.press()) applyTextFilter(); return; }
  if (details || bleSurveyStatus() != BleSurveyStatus::Listening) return;
  if (filterOptions) { selectFilterOption(); return; }
  if (view == View::Analyzer) { analyzerWaterfall = !analyzerWaterfall; return; }
  if (view == View::Radar) {
    if (sel >= radarCount) return;
    selected = bleAdvertiserAt(radarDevices[sel]);
  } else if (view == View::Devices) {
    if (sel >= bleAdvertiserCount()) return;
    selected = bleAdvertiserAt(sel);
  } else {
    if (sel >= listCount) return;
    if (view == View::Filter && !allMatches && activeCompany == BLE_NO_COMPANY) {
      if (!sel) {
        snprintf(searchText, sizeof searchText, "%s", query);
        searchKeyboard.begin(searchText, sizeof searchText);
        editingSearch = true;
        return;
      }
      if (sel == 1) {
        filterOptions = true;
        sel = top = 0;
        return;
      }
      activeCompany = shownCompany(sel);
      sel = top = listCount = 0;
      return;
    }
    selected = bleAdvertiserAt(filteredDevices[sel]);
  }
  details = true;
}
bool back() {
  if (editingSearch) { editingUuid = editingSearch = false; return true; }
  if (view == View::Analyzer && analyzerWaterfall) { analyzerWaterfall = false; return true; }
  if (details) {
    details = false;
    return true;
  }
  if (allMatches || filterOptions) {
    filterOptions = allMatches;
    allMatches = false;
    sel = top = listCount = 0;
    return true;
  }
  if (activeCompany == BLE_NO_COMPANY) {
    if (view != View::Filter || !query[0]) return false;
    query[0] = 0;
    sel = top = 0;
    return true;
  }
  activeCompany = BLE_NO_COMPANY;
  sel = top = listCount = 0;
  return true;
}
bool awake() { return true; }
void hold(int which) {
  if (details || bleSurveyStatus() != BleSurveyStatus::Listening) return;
  if (which == 1 && (view == View::Analyzer || view == View::Radar || view == View::Devices)) {
    RadioSnapshot result{};
    result.kind = RadioKind::Ble;
    result.devices = bleAdvertiserCount();
    result.reports = bleSurveyTotals().reports;
    for (int i = 0; i < bleAdvertiserCount(); ++i) {
      const auto &d = bleAdvertiserAt(i);
      result.connectable += d.connectable;
      if (d.rssi != BLE_SIGNAL_MISSING && (!result.strongestDbm || d.rssi > result.strongestDbm))
        result.strongestDbm = d.rssi;
    }
    char msg[44];
    saveRadioSnapshot(result, msg, sizeof msg);
    uiToast(msg, ICON_SD);
    return;
  }
  if (which != 0) return;
  if (editingSearch) { applyTextFilter(); return; }
  if (view == View::Filter && activeCompany == BLE_NO_COMPANY) {
    if (!filterOptions && !allMatches && sel >= COMPANY_COMMANDS && sel < listCount)
      toggleFavorite(shownCompany(sel));
    return;
  }
  bleSurveyStart(view == View::Analyzer);   // rescan: clears and relistens
  radarCount = 0;
  radarFocused = false;
  sel = top = companyCount = listCount = 0;
  activeCompany = BLE_NO_COMPANY;
  uiToast("Rescanning BLE");
}
}

const AppSpec BLE_DEVICES_APP = {[] { enter(View::Devices); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_ACTIVITY_APP = {[] { enter(View::Activity); }, bleSurveyStop, draw, tick, nullptr, nullptr, nullptr, awake, hold};
const AppSpec BLE_COMPANIES_APP = {[] { enter(View::Companies); }, bleSurveyStop, draw, tick, move, nullptr, nullptr, awake, hold};
const AppSpec BLE_ANALYZER_APP = {[] { enter(View::Analyzer); }, bleSurveyStop, draw, tick, nullptr, select, back, awake, hold};
const AppSpec BLE_RADAR_APP = {[] { enter(View::Radar); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_SERVICES_APP = {[] { enter(View::Services); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
const AppSpec BLE_FILTER_APP = {[] { enter(View::Filter); }, bleSurveyStop, draw, tick, move, select, back, awake, hold};
