#pragma once
#include <stdint.h>

// Raw 802.11 transmit helpers for the attack screens. Receive-only tools live
// in wifi_scan/wifi_sniff; this module owns the ESP32 STA/AP interface when an
// attack is actually sending frames.
namespace wifiTx {

bool beginSta();
bool beginAp(const char *ssid, const uint8_t bssid[6], uint8_t channel);
// AP+STA injector: raw management TX (deauth/disassoc) is accepted from
// the soft-AP interface even when the station is not associated.
bool beginInjectAp(uint8_t channel);
void end();
bool setChannel(uint8_t channel);
uint8_t channel();
bool send(const uint8_t *frame, uint16_t len);       // WIFI_IF_STA
bool sendAp(const uint8_t *frame, uint16_t len);     // WIFI_IF_AP
bool floodBurst(uint8_t channel, int frames, uint16_t size = 1200);
int lastError();

void randomMac(uint8_t out[6], bool locallyAdmin = true);
uint16_t nextSeq();

uint16_t buildBeacon(uint8_t *out, uint16_t cap, const char *ssid,
                     const uint8_t bssid[6], uint8_t channel, bool rsn);
uint16_t buildProbeRequest(uint8_t *out, uint16_t cap, const char *ssid,
                           const uint8_t sa[6]);
uint16_t buildProbeResponse(uint8_t *out, uint16_t cap, const char *ssid,
                            const uint8_t bssid[6], uint8_t channel, bool rsn);
uint16_t buildDeauth(uint8_t *out, uint16_t cap, const uint8_t bssid[6],
                     const uint8_t da[6], uint8_t reason);
uint16_t buildDisassoc(uint8_t *out, uint16_t cap, const uint8_t bssid[6],
                       const uint8_t da[6], uint8_t reason);
uint16_t buildCsa(uint8_t *out, uint16_t cap, const uint8_t bssid[6],
                  const uint8_t da[6], uint8_t newChannel, uint8_t count);

} // namespace wifiTx
