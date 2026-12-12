#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "esp32-hal-bt.h"
#include "radio_checks.h"
#include "apps.h"
#include "pins.h"
#include "settings.h"
#include "splash.h"
#include "ui_kit.h"

namespace {
SPIClass radioSPI(HSPI); // ESP32-S3 SPI3. The global SPI object uses SPI2.
struct RadioPins { uint8_t csn, ce; };
constexpr RadioPins radios[] = {
    {PIN_NRF1_CSN, PIN_NRF1_CE},
    {PIN_NRF2_CSN, PIN_NRF2_CE},
    {PIN_NRF3_CSN, PIN_NRF3_CE},
};

bool wifiOk, bleOk, busReady, detected[3], slow[3];
}

// Deselect every peripheral before the first display or storage transfer.
void prepareSpiPins() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  pinMode(PIN_TFT_CS, OUTPUT);
  digitalWrite(PIN_TFT_CS, HIGH);
  for (const auto &radio : radios) {
    pinMode(radio.ce, OUTPUT);
    digitalWrite(radio.ce, LOW);
    pinMode(radio.csn, OUTPUT);
    digitalWrite(radio.csn, HIGH);
  }
}

// NRF24L01+: write a distinctive value to SETUP_AW and read it back, then
// restore the previous setting. A floating/shared MISO can read 0x00 or 0xFF, which
// a single register read would mistake for a radio.
static bool nrfProbe(uint8_t csn, uint32_t hz) {
  delay(2);
  auto xfer = [&](uint8_t cmd, uint8_t val) {
    radioSPI.beginTransaction(SPISettings(hz, MSBFIRST, SPI_MODE0));
    digitalWrite(csn, LOW);
    radioSPI.transfer(cmd);
    uint8_t r = radioSPI.transfer(val);
    digitalWrite(csn, HIGH);
    radioSPI.endTransaction();
    return r;
  };
  const uint8_t SETUP_AW = 0x03, W_REG = 0x20, R_REG = 0x00;
  const uint8_t previous = xfer(R_REG | SETUP_AW, 0xFF);
  xfer(W_REG | SETUP_AW, 0x01);
  const uint8_t a = xfer(R_REG | SETUP_AW, 0xFF);
  xfer(W_REG | SETUP_AW, 0x03);
  const uint8_t b = xfer(R_REG | SETUP_AW, 0xFF);
  if (previous == 1 || previous == 2) xfer(W_REG | SETUP_AW, previous);
  const bool ok = a == 1 && b == 3;
  if (!ok) Serial.printf("NRF24 CSN=%u %lu Hz: read %02X/%02X, expected 01/03\n",
                         unsigned(csn), (unsigned long)hz, unsigned(a), unsigned(b));
  return ok;
}

static void checkExternal(bool boot) {
  busReady = radioSPI.begin(PIN_NRF_SCK, PIN_NRF_MISO, PIN_NRF_MOSI, -1);
  Serial.printf("NRF24 SPI3: %s SCK=%d MOSI=%d MISO=%d\n", busReady ? "ready" : "failed",
                PIN_NRF_SCK, PIN_NRF_MOSI, PIN_NRF_MISO);
  for (int i = 0; i < 3; ++i) {
    char label[16];
    snprintf(label, sizeof label, "NRF24 #%d", i + 1);
    if (boot) bootStep(label, "probing");
    detected[i] = busReady && nrfProbe(radios[i].csn, 4000000);
    slow[i] = busReady && !detected[i] && nrfProbe(radios[i].csn, 1000000);
    detected[i] |= slow[i];
    const char *result = !busReady ? "SPI3 init failed" : detected[i] ? "detected" : "not connected";
    if (boot) bootStepDone(!busReady ? BootState::Fail : detected[i] ? BootState::Ok : BootState::NotConnected, result);
    else Serial.printf("%s: %s\n", label, result);
  }
}

void checkRadios(bool boot) {
  if (boot) bootStep("WiFi radio", "starting");
  uint8_t mac[6] = {};
  wifiOk = WiFi.mode(WIFI_STA) && esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK;
  WiFi.mode(WIFI_OFF);
  if (boot) {
    char buf[32];
    snprintf(buf, sizeof buf, "MAC ..%02X:%02X:%02X", mac[3], mac[4], mac[5]);
    bootStepDone(wifiOk ? BootState::Ok : BootState::Fail, wifiOk ? buf : "init failed");
    bootStep("Bluetooth", "starting");
  }
  bleOk = btStarted() || btStart();
  if (bleOk) btStop();
  if (boot) bootStepDone(bleOk ? BootState::Ok : BootState::Fail, bleOk ? "controller ok" : "init failed");
  else Serial.printf("radio check: WiFi=%d BLE=%d\n", wifiOk, bleOk);
  checkExternal(boot);
}

namespace {
void draw() {
  const auto &p = kit::pal();
  const bool light = settings.mode == MODE_LIGHT;
  const uint16_t good = rd::hex(light ? 0x007A41 : 0x45EF91);
  const uint16_t bad = rd::hex(light ? 0xB71E32 : 0xFF657D);
  const int passed = wifiOk + bleOk + detected[0] + detected[1] + detected[2];
  char summary[36];
  snprintf(summary, sizeof summary, "%d of 5 checks passed", passed);
  kit::header("Radios", summary);
  const bool active[] = {WiFi.getMode() != WIFI_OFF, btStarted()};
  for (int i = 0; i < 5; ++i) {
    const bool onboard = i < 2;
    const bool ok = i == 0 ? wifiOk : i == 1 ? bleOk : detected[i - 2];
    const char *status = !ok ? (!onboard && !busReady ? "Bus error" : "Offline") :
                         !onboard ? "Online" : active[i] ? "Active" : "Idle";
    char name[20], detail[36];
    if (onboard) {
      snprintf(name, sizeof name, "%s", i ? "Bluetooth LE" : "WiFi");
      snprintf(detail, sizeof detail, "ESP32-S3  /  %s", ok ? "Controller OK" : "Init failed");
    } else {
      const auto &r = radios[i - 2];
      snprintf(name, sizeof name, "NRF24 #%d", i - 1);
      snprintf(detail, sizeof detail, "%s  /  CE %u  /  CSN %u", slow[i - 2] ? "1 MHz" : "SPI3", unsigned(r.ce), unsigned(r.csn));
    }
    const int y = kit::contentTop() + i * 67;
    const uint16_t tint = ok ? good : bad;
    rd::fillRoundRect(12, y, 296, 61, 12, p.surf);
    if (light) rd::strokeRoundRect(12, y, 296, 61, 12, 1, p.border);
    rd::text(kit::fBody(), 26, y + 8, name, p.text);
    rd::text(kit::fSmall(), 26, y + 35, detail, p.text2);
    rd::fillCircle(284 - rd::textWidth(kit::fSmall(), status), y + 30, 3, tint);
    rd::textRight(kit::fSmall(), 294, y + 23, status, tint);
  }
  kit::footer(nullptr, "recheck", true);
}

void recheck() {
  checkRadios(false);
  uiSystemNotice("Check complete");
}
}

const AppSpec RADIOS_APP = {[] { checkExternal(false); }, nullptr, draw, nullptr, nullptr, recheck};
