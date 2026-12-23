// Project Skull Breaker v3 — hardware self-test.
//
// One screen in Settings that walks through every subsystem and reports
// pass / check / fail: a full-screen colour cycle for the panel, an nRF24
// link test (each radio transmits while the others listen), WiFi (MAC + a
// quick scan to exercise the antenna), the Bluetooth controller, and the
// battery fuel gauge. It is an ordinary AppSpec, driven frame-by-frame from
// tick() so the UI stays responsive between steps.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "esp32-hal-bt.h"
#include <stdio.h>
#include "apps.h"
#include "ui.h"
#include "ui_kit.h"
#include "render.h"
#include "settings.h"
#include "fuel_gauge.h"
#include "radio_checks.h"

namespace {
namespace diag {

enum Step { S_SCREEN, S_NRF, S_WIFI, S_BLE, S_BATT, S_COUNT };
enum State : uint8_t { PENDING, RUNNING, PASS, WARN, FAIL };
enum Phase { IDLE, RUN, DONE };

const char *const NAMES[S_COUNT] = {"Screen", "2.4 GHz radios", "WiFi", "Bluetooth", "Battery"};
const char *const HINTS[S_COUNT] = {"Colour cycle", "Link test between radios",
                                    "MAC address and quick scan", "Controller start",
                                    "Fuel gauge reading"};

// Full-screen colours for the panel test.
const uint16_t SCR_COLOR[] = {rd::hex(0xFF0000), rd::hex(0x00C000), rd::hex(0x0050FF),
                              rd::hex(0xFFFFFF), rd::hex(0x000000)};
const char *const SCR_NAME[] = {"RED", "GREEN", "BLUE", "WHITE", "BLACK"};
constexpr int SCR_N = sizeof(SCR_COLOR) / sizeof(SCR_COLOR[0]);
constexpr uint32_t SCR_MS = 320;

int phase = IDLE;
int step = S_SCREEN;
bool armed = false;      // hardware step shown as "running", ready to execute
uint32_t gate = 0;       // dwell so a finished result is visible before the next
int colorIdx = 0;
uint32_t colorAt = 0;

struct Res {
  uint8_t state = PENDING;
  char detail[40] = "";
};
Res res[S_COUNT];

void resetAll() {
  for (auto &r : res) { r.state = PENDING; r.detail[0] = 0; }
}

void enter() { phase = IDLE; step = S_SCREEN; resetAll(); }

void exit() {
  WiFi.mode(WIFI_OFF);
  rx24::stop();
  phase = IDLE;
}

void beginRun() {
  resetAll();
  phase = RUN;
  step = S_SCREEN;
  colorIdx = 0;
  colorAt = millis();
  res[S_SCREEN].state = RUNNING;
  uiAppRedraw();
}

void advance(int next) {
  if (next >= S_COUNT) { phase = DONE; return; }
  step = next;
  res[step].state = RUNNING;
  armed = true;
  gate = 0;
}

// --- individual hardware tests (each blocks briefly) ----------------------
void runNrf() {
  bool present[3], heard[3][3];
  const int n = rx24::selfTest(present, heard);
  if (n == 0) { res[S_NRF].state = FAIL; snprintf(res[S_NRF].detail, sizeof res[S_NRF].detail, "None detected"); return; }
  if (n == 1) { res[S_NRF].state = WARN; snprintf(res[S_NRF].detail, sizeof res[S_NRF].detail, "Only 1 detected, no link"); return; }
  int links = 0, ok = 0;
  for (int t = 0; t < 3; ++t)
    for (int r = 0; r < 3; ++r)
      if (t != r && present[t] && present[r]) { ++links; if (heard[t][r]) ++ok; }
  res[S_NRF].state = ok == links ? PASS : ok ? WARN : FAIL;
  snprintf(res[S_NRF].detail, sizeof res[S_NRF].detail, "%d radios  /  links %d/%d", n, ok, links);
}

void runWifi() {
  WiFi.mode(WIFI_STA);
  uint8_t mac[6] = {};
  const bool ok = esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK;
  int aps = ok ? WiFi.scanNetworks(false, true, false, 150) : -1;
  if (aps < 0) aps = 0;
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
  if (ok) {
    res[S_WIFI].state = PASS;
    snprintf(res[S_WIFI].detail, sizeof res[S_WIFI].detail, "..%02X:%02X  /  %d AP%s",
             mac[4], mac[5], aps, aps == 1 ? "" : "s");
  } else {
    res[S_WIFI].state = FAIL;
    snprintf(res[S_WIFI].detail, sizeof res[S_WIFI].detail, "MAC read failed");
  }
}

void runBle() {
  const bool ok = btStarted() || btStart();
  if (ok) btStop();
  res[S_BLE].state = ok ? PASS : FAIL;
  snprintf(res[S_BLE].detail, sizeof res[S_BLE].detail, ok ? "Controller OK" : "Init failed");
}

void runBatt() {
  const FuelReading &g = fuelGaugeReading();
  if (g.state == GaugeState::Ready) {
    res[S_BATT].state = PASS;
    snprintf(res[S_BATT].detail, sizeof res[S_BATT].detail, "%u%%  /  %.2f V",
             unsigned(g.percent), g.millivolts / 1000.0);
  } else if (g.state == GaugeState::NoReading) {
    res[S_BATT].state = WARN;
    snprintf(res[S_BATT].detail, sizeof res[S_BATT].detail, "No valid cell reading");
  } else {
    res[S_BATT].state = FAIL;
    snprintf(res[S_BATT].detail, sizeof res[S_BATT].detail, "Gauge offline");
  }
}

void runStep(int s) {
  switch (s) {
    case S_NRF:  runNrf();  break;
    case S_WIFI: runWifi(); break;
    case S_BLE:  runBle();  break;
    case S_BATT: runBatt(); break;
    default: break;
  }
}

bool tick() {
  if (phase != RUN) return false;
  const uint32_t now = millis();

  if (step == S_SCREEN) {
    if (now - colorAt >= SCR_MS) {
      ++colorIdx;
      colorAt = now;
      if (colorIdx >= SCR_N) {
        res[S_SCREEN].state = PASS;
        snprintf(res[S_SCREEN].detail, sizeof res[S_SCREEN].detail, "%d colours shown", SCR_N);
        advance(S_NRF);
      }
    }
    return true;
  }

  if (armed) {        // "running" has been drawn; run it now
    runStep(step);
    armed = false;
    gate = now + 450; // leave the result on screen briefly
    return true;
  }
  if (now >= gate) advance(step + 1);
  return true;
}

void draw() {
  // Full-screen panel test owns the whole display.
  if (phase == RUN && step == S_SCREEN) {
    rd::fillRect(0, 0, rd::W, rd::H, SCR_COLOR[colorIdx]);
    const uint16_t fg = colorIdx == 3 ? rd::hex(0x000000) : rd::hex(0xFFFFFF);
    rd::textCentered(kit::fBig(), rd::W / 2, rd::H / 2 - 44, SCR_NAME[colorIdx], fg);
    rd::textCentered(kit::fSmall(), rd::W / 2, rd::H / 2 + 20, "Screen test", fg);
    return;
  }

  const auto &p = kit::pal();
  const bool light = settings.mode == MODE_LIGHT;
  const uint16_t good = rd::hex(light ? 0x007A41 : 0x45EF91);
  const uint16_t bad = rd::hex(light ? 0xB71E32 : 0xFF657D);
  const uint16_t amber = rd::hex(light ? 0xB26A00 : 0xFFC24D);

  char sub[32];
  if (phase == IDLE) {
    snprintf(sub, sizeof sub, "Self-test all hardware");
  } else if (phase == DONE) {
    int pass = 0;
    for (auto &r : res) if (r.state == PASS) ++pass;
    snprintf(sub, sizeof sub, "%d of %d passed", pass, (int)S_COUNT);
  } else {
    snprintf(sub, sizeof sub, "Testing\xe2\x80\xa6");
  }
  kit::header("Diagnostics", sub);

  int y = kit::contentTop() + 4;
  for (int i = 0; i < S_COUNT; ++i) {
    rd::fillRoundRect(12, y, 296, 54, 12, p.surf);
    if (light) rd::strokeRoundRect(12, y, 296, 54, 12, 1, p.border);
    rd::text(kit::fBody(), 26, y + 7, NAMES[i], p.text);
    const char *detail = res[i].detail[0] ? res[i].detail : HINTS[i];
    rd::text(kit::fSmall(), 26, y + 31, detail, p.text2);

    uint16_t tint = p.text3;
    const char *label = "\xe2\x80\x94"; // em dash
    switch (res[i].state) {
      case RUNNING: tint = kit::accent(); label = "\xe2\x80\xa6"; break; // ellipsis
      case PASS:    tint = good;  label = "PASS";  break;
      case WARN:    tint = amber; label = "CHECK"; break;
      case FAIL:    tint = bad;   label = "FAIL";  break;
      default: break;
    }
    rd::fillCircle(284 - rd::textWidth(kit::fSmall(), label), y + 27, 3, tint);
    rd::textRight(kit::fSmall(), 294, y + 20, label, tint);
    y += 60;
  }

  if (phase == RUN) kit::footer(nullptr, nullptr, false);
  else kit::footer(nullptr, phase == DONE ? "run again" : "start", true);
}

void select() {
  if (phase == RUN) return; // busy
  beginRun();
}

bool back() { return false; } // let BOOT close the app (exit() cleans up)

bool keepAwake() { return phase == RUN; }

} // namespace diag
} // namespace

const AppSpec DIAGNOSTICS_APP = {diag::enter, diag::exit, diag::draw, diag::tick,
    nullptr, diag::select, diag::back, diag::keepAwake, nullptr};
