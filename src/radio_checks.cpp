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

// RX only. No TX payload, TX mode or auto-acknowledgement.
namespace rx24 {
namespace {
constexpr uint8_t CONFIG = 0, EN_AA = 1, EN_RXADDR = 2, AW = 3, CH = 5,
                  RF_SETUP = 6, STATUS = 7, RPD = 9, RX_ADDR = 10,
                  RX_WIDTH = 17, FIFO_STATUS = 23;
constexpr uint8_t RX_ON = 0x0F, RX_OFF = 0x0D; // CRC16, PRIM_RX always set
int used[3], count, cursor;

void beginCommand(int i, uint8_t cmd) {
  radioSPI.beginTransaction(SPISettings(slow[i] ? 1000000 : 4000000, MSBFIRST, SPI_MODE0));
  digitalWrite(radios[i].csn, LOW);
  radioSPI.transfer(cmd);
}
void finishCommand(int i) {
  digitalWrite(radios[i].csn, HIGH);
  radioSPI.endTransaction();
}
uint8_t reg(int i, uint8_t addr) {
  beginCommand(i, addr);
  const auto value = radioSPI.transfer(0xFF);
  finishCommand(i);
  return value;
}
void setReg(int i, uint8_t addr, uint8_t value) {
  beginCommand(i, 0x20 | addr);
  radioSPI.transfer(value);
  finishCommand(i);
}
void powerDown(int i) {
  digitalWrite(radios[i].ce, LOW);
  setReg(i, CONFIG, RX_OFF);
  beginCommand(i, 0xE2); // FLUSH_RX
  finishCommand(i);
  setReg(i, STATUS, 0x40);
}
}

void stop() {
  for (int k = 0; k < count; ++k) powerDown(used[k]);
  count = 0;
}

int start(bool diagnostic, int channel) {
  stop();
  checkExternal(false);
  cursor = 0;
  for (int i = 0; i < 3; ++i) {
    if (!detected[i]) continue;
    powerDown(i);
    setReg(i, EN_AA, 0);
    setReg(i, EN_RXADDR, diagnostic ? 1 : 0);
    setReg(i, AW, 3);
    setReg(i, RF_SETUP, 0x06); // 1 Mbps
    setReg(i, CH, channel);
    if (diagnostic) {
      // Fixed V2 bench-test pipe only. No discovery or raw payload storage.
      const uint8_t address[] = {'S','B','T','1','A'};
      beginCommand(i, 0x20 | RX_ADDR);
      for (auto b : address) radioSPI.transfer(b);
      finishCommand(i);
      setReg(i, RX_WIDTH, 16);
    }
    setReg(i, CONFIG, RX_ON);
    if (reg(i, CONFIG) != RX_ON || reg(i, EN_AA) != 0 || reg(i, CH) != channel ||
        reg(i, EN_RXADDR) != (diagnostic ? 1 : 0)) {
      powerDown(i);
      continue;
    }
    used[count++] = i;
  }
  delay(2);
  if (diagnostic)
    for (int k = 0; k < count; ++k) digitalWrite(radios[used[k]].ce, HIGH);
  Serial.printf("rx24: %d receivers, %s\n", count, diagnostic ? "V2 diagnostics" : "energy only");
  return count;
}

// A bounded slice per UI loop. Each receiver covers a different part of the band.
void sample(uint16_t *hits, uint16_t *counts) {
  if (!count) return;
  const int stride = channels / count;
  for (int step = 0; step < 4; ++step) {
    for (int k = 0; k < count; ++k) {
      const int i = used[k];
      setReg(i, CH, cursor + k * stride);
      digitalWrite(radios[i].ce, HIGH);
    }
    delayMicroseconds(200); // RX settling plus detector integration
    for (int k = 0; k < count; ++k) {
      const int i = used[k], ch = cursor + k * stride;
      digitalWrite(radios[i].ce, LOW);
      const uint8_t value = reg(i, RPD);
      if (value <= 1 && counts[ch] < 65535) {
        hits[ch] += value;
        ++counts[ch];
      }
    }
    cursor = (cursor + 1) % stride;
  }
}

void pollPackets(int channel, void (*onPacket)(int radio, uint8_t source, uint8_t mode, uint64_t id)) {
  for (int k = 0; k < count; ++k) {
    const int i = used[k];
    for (int n = 0; n < 3 && !(reg(i, FIFO_STATUS) & 1); ++n) {
      uint8_t data[16];
      beginCommand(i, 0x61); // R_RX_PAYLOAD
      for (auto &b : data) b = radioSPI.transfer(0xFF);
      finishCommand(i);
      setReg(i, STATUS, 0x40);
      if (!memcmp(data, "SBT2", 4) && data[4] == 3 && data[5] == 1 && data[6] == channel) {
        // V2 sequence and sender uptime identify copies across receivers.
        uint64_t id;
        memcpy(&id, data + 8, sizeof id);
        onPacket(i, data[5], data[7], id);
      }
    }
  }
}
} // namespace rx24
