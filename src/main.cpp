// Project Skull Breaker v3 — firmware entry point.
//
// Boot: settings -> display -> splash -> boot screen that runs and shows
// REAL init steps (PSRAM test, SD mount, radios, sensors...) -> menu UI.
// A step that fails says FAIL; hardware that simply isn't wired yet says NC.
//
// Hardware notes:
// - TFT and SD share SPI2. All three NRF24s share SPI3.
// - SD wiring: see src/core/storage.cpp.
// - Controls: knob turn = move, knob press = select, BOOT (GPIO0) = back.
//
// Serial debug commands (115200 baud; see tools/devscreen.py):
//   n / p / e / b  -> next / prev / select / back
//   s              -> dump the panel contents (screenshot)
//   a              -> capture the splash frame by frame + boot screen
//   r              -> replay the intro (splash + boot checks)
//   B              -> switch serial to 921600 baud until reset (faster dumps)

#include <Arduino.h>
#include <esp_system.h>
#include "soc/rtc_cntl_struct.h"
#include <SPI.h>
#include "fuel_gauge.h"
#include "radio_checks.h"
#include "boot_banner.h"
#include "apps.h"
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <Arduino_GFX_Library.h>
#include <ESP32Encoder.h>
#include <Adafruit_NeoPixel.h>
#include "pins.h"
#include "render.h"
#include "settings.h"
#include "saver.h"
#include "splash.h"
#include "storage.h"
#include "ui.h"

// Keep the Bluetooth controller's memory: without this the Arduino core
// releases it at startup and btStart() can never succeed.
bool btInUse() { return true; }

// The core creates loopTask with 8 KB of stack by default. The Evil Portal
// request handler calls into SD/FATFS (credential capture writes
// /wifi/portal/creds.csv) deep enough to trip the stack canary at 8 KB, so
// override the core's weak getter with 16 KB.
size_t getArduinoLoopTaskStackSize(void) { return 16384; }

// ---- Display (ST7796, 320x480), shared SPI bus ----
// Arduino_HWSPI::begin() calls SPI.begin(sck, miso, mosi) on the shared SPI
// object, so pass the bus's real MISO even though the panel has none.
Arduino_DataBus *bus = new Arduino_HWSPI(
    PIN_TFT_DC, PIN_TFT_CS,
    PIN_SPI_SCK, PIN_SPI_MOSI, PIN_SPI_MISO,
    &SPI, true /* is_shared_interface */);
// Panel is ILI9488 (confirmed 2026-12-19), NOT the ST7796 the AliExpress
// listing claimed. ILI9488 over SPI only supports 18-bit color, so it must use
// the 18-bit variant (3 bytes/pixel on the wire).
Arduino_GFX *gfx = new Arduino_ILI9488_18bit(
    // ips=false: with ips=true the user's panel showed inverted colors (2026-12-10).
    // Settings > Display > Invert colors / Rotate 180 adjust this at runtime.
    bus, PIN_TFT_RST, /*rotation*/ 0, /*ips*/ false, /*width*/ 320, /*height*/ 480);

void displayApply() {
  gfx->invertDisplay(settings.invert);
  gfx->setRotation(settings.rotate ? 2 : 0); // 2 keeps 320x480
  rd::flushAll();
}

// ---- Input ----
ESP32Encoder encoder;
int64_t lastEncoderCount = 0;
constexpr int ENC_COUNTS_PER_STEP = 2; // half-quad = 2 counts per detent
constexpr int ENC_DIRECTION = -1;      // set to -1 if turning right moves UP (flipped)
constexpr uint32_t BTN_DEBOUNCE_MS = 30;

// ---- Backlight + onboard NeoPixel ----
constexpr int BL_PWM_FREQ_HZ = 5000;
constexpr int BL_PWM_RESOLUTION_BITS = 8;
constexpr int BRIGHTNESS_MIN = 8; // never fully black, or the UI can't be seen
Adafruit_NeoPixel onboardPixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);
bool screenAsleep = false;
uint32_t lastInputMs = 0;
uint32_t ledFlashUntil = 0;
bool sleptSinceTimeout = false;

void ledShow(float level) { // level 0..1 on top of the LED brightness setting
  uint32_t c = ledColorRgb();
  int b = settings.ledOn ? (int)(settings.ledBright * level + 0.5f) : 0;
  onboardPixel.setBrightness(b);
  onboardPixel.setPixelColor(0, onboardPixel.Color((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
  onboardPixel.show();
}

void ledRefresh() { ledShow(settings.ledEffect == LED_FLASH ? 0.f : 1.f); }

void ledTick() {
  static uint32_t last = 0;
  const uint32_t now = millis();
  if (!settings.ledOn || now - last < 25) return;
  last = now;
  if (settings.ledEffect == LED_BREATHE) {
    float ph = (now % 3200) / 3200.f;
    ledShow(0.08f + 0.92f * (0.5f - 0.5f * cosf(ph * 2.f * (float)M_PI)));
  } else if (settings.ledEffect == LED_FLASH) {
    ledShow((int32_t)(ledFlashUntil - now) > 0 ? 1.f : 0.f);
  }
}

int getBrightness() { return settings.brightness; }
void setBrightness(int value) {
  if (value < BRIGHTNESS_MIN) value = BRIGHTNESS_MIN;
  if (value > 255) value = 255;
  settings.brightness = value; // saved when leaving the Brightness screen
  ledcWrite(PIN_TFT_BL, value);
}

// ---- Buttons ----
constexpr uint32_t LONG_PRESS_MS = 550; // held this long = long-press action
struct Button {
  uint8_t pin;
  bool lastRaw = HIGH, stable = HIGH, down = false, longFired = false;
  uint32_t lastChange = 0, downAt = 0;
  explicit Button(uint8_t p) : pin(p) {}

  void discardWakePress() {
    stable = lastRaw = digitalRead(pin);
    lastChange = millis();
    down = false;
    longFired = false;
  }
  // 0 = nothing, 1 = short click (on release), 2 = long press (while held).
  // Short fires on release so we can tell it apart from a long press; a quick
  // tap still registers immediately.
  int poll() {
    bool raw = digitalRead(pin);
    uint32_t now = millis();
    if (raw != lastRaw) {
      lastRaw = raw;
      lastChange = now;
    }
    if (now - lastChange >= BTN_DEBOUNCE_MS && raw != stable) {
      stable = raw;
      if (stable == LOW) {
        down = true;
        downAt = now;
        longFired = false;
      } else if (down) {
        down = false;
        if (!longFired) return 1;
      }
    }
    if (down && !longFired && now - downAt >= LONG_PRESS_MS) {
      longFired = true;
      return 2;
    }
    return 0;
  }
};
Button selectBtn(PIN_ENC_SW); // knob press = select
Button backBtn(PIN_BOOT_BTN); // onboard BOOT = back

// ---- Boot checks ----
bool settingsFound = false;

bool psramTest(char *out, int n) {
  const size_t len = 256 * 1024;
  uint32_t *buf = (uint32_t *)ps_malloc(len);
  if (!buf) {
    snprintf(out, n, "alloc failed");
    return false;
  }
  const size_t words = len / 4;
  for (size_t i = 0; i < words; i++) buf[i] = (uint32_t)i * 2654435761u;
  bool ok = true;
  for (size_t i = 0; i < words && ok; i++) ok = buf[i] == (uint32_t)i * 2654435761u;
  free(buf);
  snprintf(out, n, ok ? "%u MB, tested" : "%u MB, BAD", (unsigned)(ESP.getPsramSize() >> 20));
  return ok;
}

void runBootChecks(bool firstBoot) {
  char buf[32];
  bootScreenBegin(13, settings.splash);

  bootStep("Settings", "reading NVS");
  bootStepDone(BootState::Ok, settingsFound ? "loaded" : "defaults (new)");

  bootStep("PSRAM", "testing 256 KB");
  bool ok = psramTest(buf, sizeof buf);
  bootStepDone(ok ? BootState::Ok : BootState::Fail, buf);

  bootStep("Display", "ILI9488");
  bootStepDone(BootState::Ok, "ILI9488 320x480");

  bootStep("Framebuffer", "allocating");
  bootStepDone(BootState::Ok, "2 x 300 KB PSRAM");

  bootStep("SD card", "mounting");
  ok = storageMount();
  bootStepDone(ok ? BootState::Ok : BootState::Fail, storageInfo().desc);
  if (ok) storageSetupFolders();   // ensure /usb/ducky (+ templates) exists

  bootStep("Controls", "checking");
  if (firstBoot) {
    ESP32Encoder::useInternalWeakPullResistors = puType::up;
    encoder.attachHalfQuad(PIN_ENC_A, PIN_ENC_B);
    encoder.setFilter(500); // must come after attach
    encoder.setCount(0);
    pinMode(PIN_ENC_SW, INPUT_PULLUP);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    delay(5);
  }
  if (digitalRead(PIN_BOOT_BTN) == LOW) bootStepDone(BootState::Fail, "BOOT held/stuck");
  else if (digitalRead(PIN_ENC_SW) == LOW) bootStepDone(BootState::Fail, "knob switch stuck");
  else bootStepDone(BootState::Ok, "knob + BOOT");

  bootStep("Status LED", "NeoPixel");
  bootStepDone(BootState::Ok, settings.ledOn ? "GPIO48 on" : "GPIO48 off");

  checkRadios(true);

  bootStep("Fuel gauge", "I2C 0x36");
  fuelGaugeBegin();
  const GaugeState gauge = fuelGaugeReading().state;
  bootStepDone(gauge == GaugeState::Ready ? BootState::Ok : BootState::NotConnected,
               gauge == GaugeState::Ready ? "MAX17048" :
               gauge == GaugeState::NoReading ? "no cell reading" : "unavailable");

  // A failure never stops the boot: it stays on screen a little longer so
  // it can be read, then the menu starts.
  delay(bootFinish() ? 2500 : 900);
}

void runIntro(bool firstBoot) {
  if (settings.splash) splashPlay();
  runBootChecks(firstBoot);
}

bool inputWake();

// ---- Serial debug ----
void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    switch (c) {
      case 'n': if (!inputWake()) uiMove(1); break;
      case 'p': if (!inputWake()) uiMove(-1); break;
      case 'e': if (!inputWake()) uiSelect(); break;
      case 'b': if (!inputWake()) uiBack(); break;
      case 'H': if (!inputWake()) uiHold(0); break; // simulate knob long-press
      case 'G': if (!inputWake()) uiHold(1); break; // simulate BOOT long-press
      case 'J': // Display current power status without changing hardware.
        uiSystemNotice(chargerInputPresent() ? "USB connected" : "USB removed");
        break;
      case 'F': fuelGaugeReport(); break;
      case 'T': uiTimeFrames(); break;
      case 'v': inputWake(); saverStart(true); break; // preview the screen saver
      case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8':
        inputWake(); saverStartStyle(c - '0'); break;
      case 'h': saverStop(); uiBegin(); break; // back to the home menu
      case 's':
        if (saverActive()) saverTick();
        else uiTick();
        rd::dump(Serial, false, 0, 0, rd::W, rd::H);
        break;
      case 'a':
        for (uint32_t t = 0; t <= SPLASH_TOTAL_MS; t += 40) {
          splashRender(t);
          rd::dump(Serial, true, 0, 0, rd::W, rd::H);
        }
        bootRenderAll();
        rd::dump(Serial, true, 0, 0, rd::W, rd::H);
        Serial.print("\nDONE\n");
        uiInvalidate();
        break;
      case 'r':
        uiBegin(); // release any active receiver before boot probes
        runIntro(false);
        uiInvalidate();
        break;
      case 'B':
        Serial.flush();
        Serial.updateBaudRate(921600);
        break;
      default: break;
    }
  }
}

void fatal(const char *msg) {
  Serial.println(msg);
  gfx->fillScreen(RGB565_BLACK);
  gfx->setTextColor(RGB565_RED);
  gfx->setTextSize(2);
  gfx->setCursor(10, 10);
  gfx->println(msg);
  for (;;) delay(1000);
}

void setup() {
  // Park all three PA modules first: a floating CE can leave them transmitting
  // at power-on, and 3x +27 dBm at boot collapses a weak supply.
  pinMode(PIN_NRF1_CE, OUTPUT); digitalWrite(PIN_NRF1_CE, LOW);
  pinMode(PIN_NRF2_CE, OUTPUT); digitalWrite(PIN_NRF2_CE, LOW);
  pinMode(PIN_NRF3_CE, OUTPUT); digitalWrite(PIN_NRF3_CE, LOW);
  pinMode(PIN_NRF1_CSN, OUTPUT); digitalWrite(PIN_NRF1_CSN, HIGH);
  pinMode(PIN_NRF2_CSN, OUTPUT); digitalWrite(PIN_NRF2_CSN, HIGH);
  pinMode(PIN_NRF3_CSN, OUTPUT); digitalWrite(PIN_NRF3_CSN, HIGH);
  prepareSpiPins();
  Serial.begin(115200);
  delay(200);
  Serial.print(BOOT_BANNER);
  Serial.printf("[boot] start %lu ms  reset=%d\r\n",
                (unsigned long)millis(), (int)esp_reset_reason());
  // Three E01-2G4M27D modules at max PA sag the 3V3 rail during TX, and the
  // ESP32-S3 brownout reset then reboots the board mid-attack (reset=9). On the
  // S3 the reset enable is RTCCNTL.brown_out.rst_ena - clear it and keep the
  // detector's interrupt only.
  RTCCNTL.brown_out.rst_ena = 0;

  settingsFound = settingsLoad();
  ledcAttach(PIN_TFT_BL, BL_PWM_FREQ_HZ, BL_PWM_RESOLUTION_BITS);
  ledcWrite(PIN_TFT_BL, 0); // dark until the first frame is ready
  onboardPixel.begin();
  ledRefresh();

  // 40 MHz SPI. Pins 10/11/12/13 ARE the S3's native FSPI IO-MUX pins, so the
  // bus runs at full hardware speed (the earlier white screen was the wrong
  // driver, never the clock). On bare 30 AWG hand-wiring, higher clocks corrupt
  // bytes on the wire -- a framebuffer dump confirmed the rendering itself is
  // clean, so stray white on the panel is SPI signal integrity, not code.
  // Dropping to 20 MHz nearly cleared it; this 40 MHz setting assumes ~33 ohm
  // series resistors are fitted on SCK (GPIO12) and MOSI (GPIO11) near the ESP32
  // to damp reflections. rd::heal() still repaints any stray glitch the diff
  // would freeze. With the resistors in, 60 MHz is worth a try.
  if (!gfx->begin(40000000)) {
    Serial.println("Display init FAILED. Check SCL/SDA/CS/DC/RST wiring.");
    for (;;) delay(1000);
  }

  if (!psramFound() || !rd::begin(gfx)) fatal("PSRAM framebuffer alloc failed");

  rd::clear(rd::hex(0x0A0B0D));
  displayApply(); // invert / rotation, then pushes the first frame
  setBrightness(settings.brightness);

  runIntro(true);

  uiBegin();
  if (!settings.setupDone) uiOpenApp(&SETUP_WIZARD_APP); // first boot only
  uiTick();
  lastInputMs = millis();
  Serial.println("Menu UI running.");
}

void wakeDisplay() {
  screenAsleep = false;
  lastInputMs = millis();
  gfx->displayOn();
  ledRefresh();
  uiInvalidate();
  uiTick();
  rd::flushAll();
  ledcWrite(PIN_TFT_BL, settings.brightness);
  Serial.println("display: awake");
}

int sleepRemainingSeconds() {
  const uint32_t seconds = TIMEOUT_SECONDS[settings.timeout];
  if (!seconds || uiKeepAwake()) return -1;
  const bool useSaver = settings.saver != SAVER_OFF;
  const bool running = useSaver && saverActive();
  const uint32_t wait = useSaver && !running ? SAVER_WAIT_SECONDS[settings.saverWait] : 0;
  const uint32_t elapsed = millis() - (running ? saverStartedAt() : lastInputMs);
  const uint32_t limit = (seconds + wait) * 1000UL;
  return elapsed >= limit ? 0 : (limit - elapsed + 999) / 1000;
}

void wakeForNotification() {
  lastInputMs = millis();
  if (saverActive()) saverStop();
  if (screenAsleep) wakeDisplay();
}

void sleepUntilInputOrStorage() {
  static constexpr gpio_num_t pins[] = {static_cast<gpio_num_t>(PIN_ENC_A), static_cast<gpio_num_t>(PIN_ENC_B),
      static_cast<gpio_num_t>(PIN_ENC_SW), static_cast<gpio_num_t>(PIN_BOOT_BTN)};
  gpio_int_type_t level[4] = {GPIO_INTR_LOW_LEVEL, GPIO_INTR_LOW_LEVEL,
                            GPIO_INTR_LOW_LEVEL, GPIO_INTR_LOW_LEVEL};
  for (int i = 0; i < 2; ++i)
    if (!gpio_get_level(pins[i])) level[i] = GPIO_INTR_HIGH_LEVEL;

  esp_err_t result = ESP_OK;
  for (int i = 0; i < 4 && result == ESP_OK; ++i)
    result = gpio_wakeup_enable(pins[i], level[i]);
  if (result == ESP_OK) result = esp_sleep_enable_gpio_wakeup();
  // DET is unwired. Wake the CPU for the next SD check without lighting the display.
  if (result == ESP_OK)
    result = esp_sleep_enable_timer_wakeup(max<uint32_t>(10, storagePollDelayMs()) * 1000ULL);
  if (result == ESP_OK) result = esp_light_sleep_start();

  for (gpio_num_t pin : pins) gpio_wakeup_disable(pin);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

  bool controlWake = result == ESP_OK && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
  if (result == ESP_OK && !sleptSinceTimeout) {
    sleptSinceTimeout = true;
    Serial.println("power: light sleep confirmed");
  }
  if (result != ESP_OK) {
    // A control can become active before the CPU actually enters sleep.
    for (int i = 0; i < 4; ++i)
      controlWake |= gpio_get_level(pins[i]) == (level[i] == GPIO_INTR_HIGH_LEVEL);
    if (!controlWake) delay(25); // SDK veto: keep checking storage without busy-spinning
  }
  if (controlWake) {
    lastEncoderCount = encoder.getCount();
    selectBtn.discardWakePress();
    backBtn.discardWakePress();
    wakeDisplay();
  }
}

// Any input: wakes the screen / ends the screen saver (and is swallowed),
// or else counts as activity.
bool inputWake() {
  lastInputMs = millis();
  if (settings.ledEffect == LED_FLASH) ledFlashUntil = millis() + 90;
  bool swallowed = false;
  if (saverActive()) {
    saverStop();
    uiInvalidate();
    swallowed = true;
  }
  if (screenAsleep) {
    wakeDisplay();
    swallowed = true;
  }
  return swallowed;
}

// Polled from long-running attack loops so a quick BOOT tap is never missed
// (the main loop can be blocked for hundreds of ms by a BLE burst).
bool uiBackTap() {
  switch (backBtn.poll()) {
    case 1: if (!inputWake()) uiBack(); return true;
    case 2: if (!inputWake()) uiHold(1); return true;
  }
  return false;
}

void loop() {
  // Knob: apply all detents since last loop, then render once.
  int64_t count = encoder.getCount();
  int steps = (int)((count - lastEncoderCount) / ENC_COUNTS_PER_STEP);
  if (steps) {
    lastEncoderCount += (int64_t)steps * ENC_COUNTS_PER_STEP;
    Serial.printf("knob: count %lld -> %d step(s)\n", count, steps);
    // A turn while the screen saver is up (display still on) should move the
    // selection, not merely dismiss the saver -- otherwise the first click
    // after the saver kicks in appears to do nothing. Only a turn that wakes
    // the display from OFF is swallowed (you can't see the screen to aim it).
    const bool wasAsleep = screenAsleep;
    inputWake();
    if (!wasAsleep) uiMove(steps * ENC_DIRECTION);
  }
  switch (selectBtn.poll()) {
    case 1: if (!inputWake()) uiSelect(); break;
    case 2: if (!inputWake()) uiHold(0); break; // knob held
  }
  switch (backBtn.poll()) {
    case 1: if (!inputWake()) uiBack(); break;
    case 2: if (!inputWake()) uiHold(1); break; // BOOT held
  }
  handleSerial();
  if (chargerInputChanged()) {
    uiSystemNotice(chargerInputPresent() ? "USB connected" : "USB removed");
    fuelGaugeReport();
  }
  if (storagePoll()) uiStorageChanged();
  if (fuelGaugePoll()) uiInvalidate();

  const bool keepAwake = uiKeepAwake();
  if (keepAwake) lastInputMs = millis(); // e.g. live signal monitor
  const bool saverEnabled = settings.saver != SAVER_OFF;
  const uint32_t idle = millis() - lastInputMs;
  if (!saverActive() && !screenAsleep && saverEnabled &&
      idle >= SAVER_WAIT_SECONDS[settings.saverWait] * 1000UL)
    saverStart(false);

  static int lastWarning = 0;
  const int remaining = screenAsleep ? -1 : sleepRemainingSeconds();
  const int warning = remaining > 0 && remaining <= 5 ? remaining : 0;
  if (warning != lastWarning) {
    lastWarning = warning;
    uiInvalidate();
    if (warning) Serial.printf("power: sleep in %d s\n", warning);
  }
  if (remaining == 0) {
    screenAsleep = true;
    sleptSinceTimeout = false;
    saverStop();
    ledcWrite(PIN_TFT_BL, 0);
    onboardPixel.clear();
    onboardPixel.show();
    gfx->displayOff();
    Serial.println("display: off");
  }
  if (screenAsleep) {
    sleepUntilInputOrStorage();
    return;
  }
  radioWatchTick(); // periodic nRF24 presence check (idle-gated, non-destructive)
  ledTick();
  if (saverActive()) saverTick();
  else uiTick();
  // Background self-heal: repaints one rotating band so any SPI-wire glitch the
  // diff froze on the panel (stray white speck/line) clears within ~1 s. Runs on
  // every screen, same pixels, negligible cost. See rd::heal() in render.cpp.
  rd::heal();
}
