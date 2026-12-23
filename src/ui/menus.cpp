// Project Skull Breaker v3 â€” MENU LAYOUT. Edit this file to change menus.
//
// Each entry: { label, subtitle, kind, ref, icon }   (see include/ui.h)
//   - Feature slot:  { "Name", "Short line", ItemKind::Placeholder, nullptr, ICON_xxx }
//   - Submenu:       define its items + Menu ABOVE the menu that links to it,
//                    then { "Name", "Short line", ItemKind::Submenu, &YOUR_MENU, ICON_xxx }
//   - Setting:       write an OptionSpec / SliderSpec / ToggleSpec / ActionSpec
//                    and point `ref` at it. Store the value in `settings`
//                    (include/settings.h) so it is saved across reboots.
//   - icon may be nullptr. Icons: ICON_* in include/gen/assets.h
//     (add new ones in tools/gen_assets.py).
// Keep labels under ~18 characters, subtitles under ~30.

#include <Arduino.h>
#include "settings.h"
#include "storage.h"
#include "apps.h"
#include "attacks.h"
#include "tools.h"
#include "saver.h"
#include "ui.h"

#define COUNT(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

// ================================================================ Display
static const SliderSpec BRIGHTNESS = {
    "Screen backlight", 8, 8,
    [] { return getBrightness(); },
    [](int v) { setBrightness(v); },
};
static const OptionSpec THEME = {
    THEME_COUNT,
    [](int i) { return THEMES[i].name; },
    [] { return (int)settings.theme; },
    [](int i) { settings.theme = i; ledRefresh(); },
    [](int i) { return THEMES[i].rgb; },
};
static const OptionSpec MODE = {
    MODE_COUNT,
    [](int i) { return MODE_NAMES[i]; },
    [] { return (int)settings.mode; },
    [](int i) { settings.mode = i; },
    nullptr,
};
static const OptionSpec LAYOUT = {
    LAYOUT_COUNT,
    [](int i) { return LAYOUT_NAMES[i]; },
    [] { return (int)settings.layout; },
    [](int i) { settings.layout = i; },
    nullptr,
};
static const OptionSpec TIMEOUT = {
    TIMEOUT_COUNT,
    [](int i) { return TIMEOUT_NAMES[i]; },
    [] { return (int)settings.timeout; },
    [](int i) { settings.timeout = i; },
    nullptr,
};
static const OptionSpec SAVER = {
    SAVER_COUNT,
    [](int i) { return SAVER_NAMES[i]; },
    [] { return (int)settings.saver; },
    [](int i) { settings.saver = i; },
    nullptr,
};
static const OptionSpec SAVER_WAIT = {
    SAVER_WAIT_COUNT,
    [](int i) { return SAVER_WAIT_NAMES[i]; },
    [] { return (int)settings.saverWait; },
    [](int i) { settings.saverWait = i; },
    nullptr,
};
static const ActionSpec SAVER_PREVIEW = {
    nullptr,
    [] {
      saverStart(true);
      return (const char *)nullptr;
    },
};
static const ToggleSpec SPLASH = {
    [] { return (int)settings.splash; },
    [](int on) { settings.splash = on; },
};
static const ToggleSpec INVERT = {
    [] { return (int)settings.invert; },
    [](int on) { settings.invert = on; displayApply(); },
};
static const ToggleSpec ROTATE = {
    [] { return (int)settings.rotate; },
    [](int on) { settings.rotate = on; displayApply(); },
};
static const MenuItem DISPLAY_ITEMS[] = {
    {"Brightness", "Screen backlight", ItemKind::Slider, &BRIGHTNESS, ICON_BRIGHTNESS},
    {"Theme", "Accent color", ItemKind::Option, &THEME, ICON_THEME},
    {"Mode", "Dark or light", ItemKind::Option, &MODE, ICON_MODE},
    {"Layout", "Menu style", ItemKind::Option, &LAYOUT, ICON_LAYOUT},
    {"Screen saver", "Animation when idle", ItemKind::Option, &SAVER, ICON_SAVER},
    {"Saver starts", "Idle time before the saver", ItemKind::Option, &SAVER_WAIT, ICON_CLOCK},
    {"Preview saver", "Any input to exit", ItemKind::Action, &SAVER_PREVIEW, ICON_PLAY},
    {"Sleep timeout", "Delay after saver or last input", ItemKind::Option, &TIMEOUT, ICON_POWER},
    {"Boot animation", "Skull splash at power on", ItemKind::Toggle, &SPLASH, ICON_BOOT},
    {"Invert colors", "If colors look inverted", ItemKind::Toggle, &INVERT, ICON_APPEARANCE},
    {"Rotate 180", "If the screen is upside down", ItemKind::Toggle, &ROTATE, ICON_ROTATE},
};
static const Menu DISPLAY_MENU = {"Display", "Screen, theme and layout", DISPLAY_ITEMS,
                                  COUNT(DISPLAY_ITEMS)};

// ==================================================================== LED
static const ToggleSpec LED_ON = {
    [] { return (int)settings.ledOn; },
    [](int on) { settings.ledOn = on; ledRefresh(); },
};
static const OptionSpec LED_COLOR = {
    LED_COLOR_COUNT,
    [](int i) { return i == 0 ? "Match theme" : THEMES[i - 1].name; },
    [] { return (int)settings.ledColor; },
    [](int i) { settings.ledColor = i; ledRefresh(); },
    [](int i) { return THEMES[i == 0 ? settings.theme : i - 1].rgb; },
};
static const SliderSpec LED_BRIGHT = {
    "Onboard NeoPixel", 0, 8,
    [] { return (int)settings.ledBright; },
    [](int v) { settings.ledBright = v; ledRefresh(); },
};
static const OptionSpec LED_EFFECT = {
    LED_EFFECT_COUNT,
    [](int i) { return LED_EFFECT_NAMES[i]; },
    [] { return (int)settings.ledEffect; },
    [](int i) { settings.ledEffect = i; ledRefresh(); },
    nullptr,
};
static const MenuItem LED_ITEMS[] = {
    {"LED", "Onboard NeoPixel on/off", ItemKind::Toggle, &LED_ON, ICON_POWER},
    {"Color", "Follow theme or pick one", ItemKind::Option, &LED_COLOR, ICON_THEME},
    {"Brightness", "LED level", ItemKind::Slider, &LED_BRIGHT, ICON_BRIGHTNESS},
    {"Effect", "Solid, breathe or flash", ItemKind::Option, &LED_EFFECT, ICON_PULSE},
};
static const Menu LED_MENU = {"LED", "Onboard status light", LED_ITEMS, COUNT(LED_ITEMS)};

// ================================================================ Storage
static const ActionSpec REMOUNT = {
    nullptr,
    [] {
      static char msg[40];
      if (storageMount()) snprintf(msg, sizeof msg, "Mounted %s", storageInfo().desc);
      else snprintf(msg, sizeof msg, "!Mount failed: %s", storageInfo().desc);
      return (const char *)msg;
    },
};
static const ActionSpec SETUP_FOLDERS = {
    nullptr,
    [] {
      static char msg[40];
      uiBusy("Creating folders");
      int made = storageSetupFolders();
      if (made < 0) return "!No SD card mounted";
      if (made == 0) return "Folders already set up";
      snprintf(msg, sizeof msg, "Created %d folders", made);
      return (const char *)msg;
    },
};
static const ActionSpec FORMAT = {
    "Erase EVERYTHING on the card?",
    [] {
      static char msg[44];
      uiBusy("Formatting card");
      storageFormat(msg, sizeof msg);
      return (const char *)msg;
    },
};
static const MenuItem STORAGE_ITEMS[] = {
    {"Card info", "Type, size and free space", ItemKind::StorageInfo, nullptr, ICON_SD},
    {"Browse files", "Folders and files on the card", ItemKind::App, &FILES_APP, ICON_FOLDER},
    {"Remount card", "After swapping cards", ItemKind::Action, &REMOUNT, ICON_RESTORE},
    {"Set up folders", "wifi, bluetooth, nrf24, logs...", ItemKind::Action, &SETUP_FOLDERS, ICON_FOLDER_ADD},
    {"Format card", "Erase + FAT32 + folders", ItemKind::Action, &FORMAT, ICON_SD_X},
};
static const Menu STORAGE_MENU = {"Storage", "microSD card", STORAGE_ITEMS, COUNT(STORAGE_ITEMS)};

// ================================================================= System
static const ActionSpec RESTART = {
    "Restart the device now?",
    [] {
      settingsSave();
      delay(100);
      ESP.restart();
      return (const char *)nullptr;
    },
};
static const ActionSpec RESTORE = {
    "Restore all settings?",
    [] {
      settingsRestoreDefaults();
      setBrightness(settings.brightness);
      ledRefresh();
      displayApply();
      return "Settings restored";
    },
};
static const MenuItem SYSTEM_ITEMS[] = {
    {"About", "Firmware and hardware", ItemKind::About, nullptr, ICON_ABOUT},
    {"Run setup", "First-boot wizard again", ItemKind::App, &SETUP_WIZARD_APP, ICON_SYSTEM},
    {"Update from SD", "Flash /system/firmware.bin", ItemKind::App, &OTA_UPDATE_APP, ICON_RESTORE},
    {"Restart", "Reboot the device", ItemKind::Action, &RESTART, ICON_POWER},
    {"Restore defaults", "Reset every setting", ItemKind::Action, &RESTORE, ICON_RESTORE},
};
static const Menu SYSTEM_MENU = {"System", "Device and firmware", SYSTEM_ITEMS, COUNT(SYSTEM_ITEMS)};

// =================================================================== WiFi
// Two clearly separate sections: SNIFFERS are passive, listen-only tools;
// ATTACKS drive real TX (raw 802.11, BLE advertising, or nRF24) and are
// intended for authorized equipment/networks only.


static const MenuItem WIFI_SNIFF_ITEMS[] = {
    {"Scan networks", "Nearby access points", ItemKind::App, &WIFI_SCAN_APP, ICON_WIFI},
    {"Channels", "Channel graph and live waterfall", ItemKind::App, &WIFI_CHANNELS_APP, ICON_RADIO},
    {"Probe requests", "Devices searching for networks", ItemKind::App, &WIFI_PROBES_APP, ICON_WIFI},
    {"Beacons", "Access-point beacon frames", ItemKind::App, &WIFI_BEACONS_APP, ICON_RADIO},
    {"Stations", "Clients seen on networks", ItemKind::App, &WIFI_STATIONS_APP, ICON_SYSTEM},
    {"Deauth detector", "Spot deauth attacks nearby", ItemKind::App, &WIFI_DEAUTH_APP, ICON_ABOUT},
    {"Packet monitor", "Live traffic across channels", ItemKind::App, &WIFI_PACKETS_APP, ICON_LAYOUT},
    {"Packet capture", "Save frames as PCAP for Wireshark", ItemKind::App, &WIFI_CAPTURE_APP, ICON_SD},
    {"EAPOL / PMKID", "Handshake frames nearby", ItemKind::App, &WIFI_EAPOL_APP, ICON_SD},
    {"Pwnagotchi detect", "Pwnagotchis broadcasting nearby", ItemKind::App, &WIFI_PWN_APP, ICON_BLUETOOTH},
    {"Hidden SSIDs", "Recover names from probes", ItemKind::App, &WIFI_HIDDEN_APP, ICON_THEME},
    {"Security overview", "Encryption types nearby", ItemKind::App, &WIFI_SECURITY_APP, ICON_POWER},
    {"Vendor summary", "Group devices by maker", ItemKind::App, &WIFI_VENDOR_APP, ICON_FOLDER},
};
static const Menu WIFI_SNIFF_MENU = {"Sniffers", "Passive - listen only", WIFI_SNIFF_ITEMS,
                                     COUNT(WIFI_SNIFF_ITEMS), MenuLayout::NumberedList};

// Full interface previews (src/apps/app_attacks.cpp): overview -> target picker ->
// config -> armed readout. None transmit; there is no TX path behind them.
static const MenuItem WIFI_ATTACK_ITEMS[] = {
    {"Beacon spam", "Flood fake network names", ItemKind::App, &ATK_BEACON_SPAM, ICON_RADIO},
    {"Rickroll beacon", "Joke SSID broadcast", ItemKind::App, &ATK_RICKROLL, ICON_RADIO},
    {"Deauth flood", "Disconnect frames", ItemKind::App, &ATK_DEAUTH, ICON_ABOUT},
    {"Probe flood", "Mass probe requests", ItemKind::App, &ATK_PROBE_FLOOD, ICON_WIFI},
    {"Evil twin", "Clone a nearby AP", ItemKind::App, &ATK_EVIL_TWIN, ICON_LAYOUT},
    {"Evil portal", "Captive-portal page", ItemKind::App, &ATK_EVIL_PORTAL, ICON_SYSTEM},
    {"Karma", "Answer probe requests", ItemKind::App, &ATK_KARMA, ICON_THEME},
    {"Channel switch", "Channel-switch frames", ItemKind::App, &ATK_CHAN_SWITCH, ICON_MODE},
};
static const Menu WIFI_ATTACK_MENU = {"Attacks", "Transmit - authorized use", WIFI_ATTACK_ITEMS,
                                      COUNT(WIFI_ATTACK_ITEMS), MenuLayout::NumberedList};

static const MenuItem WIFI_ITEMS[] = {
    {"Sniffers", "Listen-only tools", ItemKind::Submenu, &WIFI_SNIFF_MENU, ICON_RADIO},
    {"Attacks", "Transmit - authorized", ItemKind::Submenu, &WIFI_ATTACK_MENU, ICON_ATTACK},
};
static const Menu WIFI_MENU = {"WiFi", "2.4 GHz networks", WIFI_ITEMS, COUNT(WIFI_ITEMS), MenuLayout::Cards};

static const MenuItem BLE_SNIFF_ITEMS[] = {
    {"BLE analyzer", "Advertisement summary and waterfall", ItemKind::App, &BLE_ANALYZER_APP, nullptr},
    {"BLE radar", "Nearby devices and estimated range", ItemKind::App, &BLE_RADAR_APP, nullptr},
    {"Nearby advertisers", "Names, vendors and live signal", ItemKind::App, &BLE_DEVICES_APP, nullptr},
    {"Advertisement monitor", "Live traffic and report history", ItemKind::App, &BLE_ACTIVITY_APP, nullptr},
    {"Advertised services", "Broadcast service UUIDs", ItemKind::App, &BLE_SERVICES_APP, nullptr},
    {"Company ID filter", "Search and save company IDs", ItemKind::App, &BLE_FILTER_APP, nullptr},
    {"Vendor summary", "Group addresses by vendor", ItemKind::App, &BLE_COMPANIES_APP, nullptr},
    {"Packet capture", "Save advertising as PCAP for Wireshark", ItemKind::App, &BLE_CAPTURE_APP, nullptr},
    {"Find My tracker", "Range and direction to a tag", ItemKind::App, &TRACKER_SCAN_APP, nullptr},
};
static const Menu BLE_SNIFF_MENU = {"Sniffers", "Passive - listen only", BLE_SNIFF_ITEMS,
                                   COUNT(BLE_SNIFF_ITEMS), MenuLayout::NumberedList};
static const MenuItem BLE_ATTACK_ITEMS[] = {
    {"Sour Apple", "Apple pairing prompts", ItemKind::App, &ATK_SOUR_APPLE, ICON_ATTACK},
    {"Swift Pair spam", "Windows pairing prompts", ItemKind::App, &ATK_SWIFT_SPAM, ICON_ATTACK},
    {"Swift Pair message", "Custom device name", ItemKind::App, &ATK_SWIFT_MSG, ICON_ATTACK},
    {"Android spam", "Fast Pair prompts", ItemKind::App, &ATK_ANDROID_SPAM, ICON_ATTACK},
    {"BLE beacon spam", "Random advertisers", ItemKind::App, &ATK_BLE_BEACON, ICON_ATTACK},
    {"BT spam all", "Cycle every profile", ItemKind::App, &ATK_BT_SPAM_ALL, ICON_ATTACK},
    {"BLE spoofer", "Clone a nearby device", ItemKind::App, &ATK_BLE_SPOOF, ICON_ATTACK},
};
static const Menu BLE_ATTACK_MENU = {"Attacks", "Transmit - authorized use", BLE_ATTACK_ITEMS,
                                     COUNT(BLE_ATTACK_ITEMS), MenuLayout::NumberedList};
static const MenuItem BLE_ITEMS[] = {
    {"Sniffers", "Listen-only tools", ItemKind::Submenu, &BLE_SNIFF_MENU, ICON_BLUETOOTH},
    {"Attacks", "Transmit - authorized", ItemKind::Submenu, &BLE_ATTACK_MENU, ICON_ATTACK},
};
static const Menu BLE_MENU = {"Bluetooth", "Bluetooth Low Energy", BLE_ITEMS,
                              COUNT(BLE_ITEMS), MenuLayout::Cards};

static const MenuItem RF_RX_ITEMS[] = {
    {"Spectrum scanner", "Live bars and waterfall", ItemKind::App, &RF_SPECTRUM_APP},
    {"Noise analyzer", "Band activity over time", ItemKind::App, &RF_NOISE_APP},
    {"Channel activity", "WiFi, BLE and Zigbee bands", ItemKind::App, &RF_BANDS_APP},
    {"Packet feed", "Captured ESB packets", ItemKind::App, &RF_FEED_APP},
    {"Activity analyzer", "Live frequencies and bursts", ItemKind::App, &RF_ACTIVITY_APP},
    {"Jammer detector", "Spot broadband or carrier jamming", ItemKind::App, &RF_JAMMER_APP},
};
static const Menu RF_RX_MENU = {"Receivers", "2.4 GHz  /  Listen only", RF_RX_ITEMS,
                                COUNT(RF_RX_ITEMS), MenuLayout::NumberedList};
static const MenuItem RF_PREVIEWS[] = {
    {"Protokill", "Jam a HID dongle link", ItemKind::App, &ATK_PROTOKILL, ICON_ATTACK},
    {"MouseJack scan", "Find vulnerable dongles", ItemKind::App, &ATK_MOUSEJACK_SCAN, ICON_ATTACK},
    {"MouseJack inject", "Inject HID keystrokes", ItemKind::App, &ATK_MOUSEJACK_INJECT, ICON_ATTACK},
    {"Packet flood", "Saturate a channel", ItemKind::App, &ATK_PACKET_FLOOD, ICON_ATTACK},
    {"Jammer", "Deny the 2.4 GHz band", ItemKind::App, &ATK_RF_JAMMER, ICON_ATTACK},
};
static const Menu RF_PREVIEW_MENU = {"Attacks", "Transmit - authorized use", RF_PREVIEWS,
                                     COUNT(RF_PREVIEWS), MenuLayout::NumberedList};
static const MenuItem RF_ITEMS[] = {
    {"Receivers", "Live activity", ItemKind::Submenu, &RF_RX_MENU, ICON_RADIO},
    {"Attacks", "Transmit - authorized", ItemKind::Submenu, &RF_PREVIEW_MENU, ICON_ATTACK},
};
static const Menu RF_MENU = {"2.4 GHz", "NRF24  /  SPI3", RF_ITEMS, COUNT(RF_ITEMS), MenuLayout::Cards};

// ================================================================== Tools
static const MenuItem TOOLS_ITEMS[] = {
    {"USB Rubber Ducky", "Run DuckyScript .txt from SD", ItemKind::App, &DUCKY_APP, ICON_FILE},
    {"Find My beacon", "Make this device trackable", ItemKind::App, &FINDMY_APP, ICON_BLUETOOTH},
};
static const Menu TOOLS_MENU = {"Tools", "Utilities", TOOLS_ITEMS, COUNT(TOOLS_ITEMS)};

// =============================================================== Settings
static const MenuItem SETTINGS_ITEMS[] = {
    {"Display", "Brightness, theme, layout", ItemKind::Submenu, &DISPLAY_MENU, ICON_DISPLAY},
    {"LED", "Onboard status light", ItemKind::Submenu, &LED_MENU, ICON_LED},
    {"Storage", "microSD card", ItemKind::Submenu, &STORAGE_MENU, ICON_SD},
    {"Battery", "Cell charge and voltage", ItemKind::App, &BATTERY_APP, ICON_BATTERY},
    {"Radios", "WiFi, BLE and NRF24", ItemKind::App, &RADIOS_APP, ICON_RADIO},
    {"Diagnostics", "Self-test all hardware", ItemKind::App, &DIAGNOSTICS_APP, ICON_PULSE},
    {"System", "About, restart, reset", ItemKind::Submenu, &SYSTEM_MENU, ICON_SYSTEM},
};
static const Menu SETTINGS_MENU = {"Settings", "Configure the device", SETTINGS_ITEMS,
                                   COUNT(SETTINGS_ITEMS)};

// ====================================== Main menu (first screen after boot)
static const MenuItem MAIN_ITEMS[] = {
    {"WiFi", "Wireless networks", ItemKind::Submenu, &WIFI_MENU, ICON_WIFI},
    {"Bluetooth", "Bluetooth tools", ItemKind::Submenu, &BLE_MENU, ICON_BLUETOOTH},
    {"2.4 GHz", "NRF24 radios", ItemKind::Submenu, &RF_MENU, ICON_RADIO},
    {"Tools", "Utilities", ItemKind::Submenu, &TOOLS_MENU, ICON_TOOLS},
    {"Files", "Browse the SD card", ItemKind::App, &FILES_APP, ICON_FOLDER},
    {"Settings", "Display, LED, storage", ItemKind::Submenu, &SETTINGS_MENU, ICON_SETTINGS},
};
const Menu MAIN_MENU = {"Skull Breaker", "Choose a module", MAIN_ITEMS, COUNT(MAIN_ITEMS)};
