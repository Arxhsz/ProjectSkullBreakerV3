// Project Skull Breaker v3 — feature apps (ItemKind::App screens).
// Each is an AppSpec (include/ui.h) linked from src/ui/menus.cpp.
#pragma once
#include "ui.h"

extern const AppSpec WIFI_SCAN_APP;     // scan list -> details -> signal monitor
extern const AppSpec WIFI_CHANNELS_APP; // channel analyzer (live)

// Passive sniffers (src/wifi/app_wifi_sniff.cpp) — all over the promiscuous engine.
extern const AppSpec WIFI_PROBES_APP;
extern const AppSpec WIFI_HIDDEN_APP;
extern const AppSpec WIFI_BEACONS_APP;
extern const AppSpec WIFI_STATIONS_APP;
extern const AppSpec WIFI_DEAUTH_APP;
extern const AppSpec WIFI_PACKETS_APP;
extern const AppSpec WIFI_EAPOL_APP;
extern const AppSpec WIFI_PWN_APP;
extern const AppSpec WIFI_SECURITY_APP;
extern const AppSpec WIFI_VENDOR_APP;
extern const AppSpec WIFI_CAPTURE_APP;   // raw 802.11 capture -> PCAP/CSV (src/wifi/app_wifi_capture.cpp)

extern const AppSpec BLE_DEVICES_APP;
extern const AppSpec BLE_ACTIVITY_APP;
extern const AppSpec BLE_COMPANIES_APP;
extern const AppSpec BLE_ANALYZER_APP;
extern const AppSpec BLE_RADAR_APP;
extern const AppSpec BLE_SERVICES_APP;
extern const AppSpec BLE_FILTER_APP;
extern const AppSpec BLE_CAPTURE_APP;    // advertising capture -> PCAP/CSV (src/ble/app_ble_capture.cpp)

extern const AppSpec FILES_APP;
void filesAppStorageChanged();

extern const AppSpec BATTERY_APP;

extern const AppSpec RADIOS_APP;

extern const AppSpec DIAGNOSTICS_APP; // hardware self-test (src/hardware/diagnostics.cpp)

extern const AppSpec SETUP_WIZARD_APP; // first-boot setup wizard (src/ui/setup_wizard.cpp)
extern const AppSpec OTA_UPDATE_APP;   // SD-card firmware updater (src/ui/app_update.cpp)

extern const AppSpec RF_SPECTRUM_APP, RF_NOISE_APP, RF_BANDS_APP, RF_ACTIVITY_APP, RF_FEED_APP;
extern const AppSpec RF_JAMMER_APP;      // 2.4 GHz jammer detector (src/rf24/app_rf24_jammer.cpp)
