// Project Skull Breaker v3 — attack UI previews (src/apps/app_attacks.cpp).
//
// These are ItemKind::App screens that present the FULL operator interface
// for each listed attack — an overview, a live target picker (e.g. the WiFi
// access-point list), an editable parameter screen, and an "armed" readout —
// so the menus look and feel complete.
//
// Start transmits on the ESP32 WiFi radio, the BLE radio, or the nRF24 modules,
// depending on the attack. Use only on authorized equipment/networks.
#pragma once
#include "ui.h"

// WiFi
extern const AppSpec ATK_BEACON_SPAM, ATK_RICKROLL, ATK_DEAUTH, ATK_PROBE_FLOOD,
                     ATK_EVIL_TWIN, ATK_EVIL_PORTAL, ATK_KARMA, ATK_CHAN_SWITCH;
// Bluetooth LE
extern const AppSpec ATK_SOUR_APPLE, ATK_SWIFT_SPAM, ATK_SWIFT_MSG, ATK_ANDROID_SPAM,
                     ATK_BLE_BEACON, ATK_BT_SPAM_ALL, ATK_BLE_SPOOF;
// 2.4 GHz / nRF24
extern const AppSpec ATK_PROTOKILL, ATK_MOUSEJACK_SCAN, ATK_MOUSEJACK_INJECT,
                     ATK_PACKET_FLOOD, ATK_RF_JAMMER;
