#pragma once

void prepareSpiPins();
void checkRadios(bool boot);

// Periodic, non-destructive nRF24 presence check. Call once per loop; it
// self-throttles and only probes when the radios are idle, so it never
// disturbs active sniffing or transmitting. Posts a notice up top on a change
// and keeps a persistent note while a module that booted connected is missing.
void radioWatchTick();
const char *radioFaultText(); // persistent status-bar note, or nullptr

#include <stdint.h>
namespace rx24 {
constexpr int channels = 126;
int start();
void stop();
bool busy(); // true while a receiver, sniffer, carrier or flood is active
using HitHandler = void (*)(int channel, int radio, uint32_t now);
void sample(uint16_t *hits, uint16_t *counts, HitHandler onHit = nullptr);

// Receive-only pseudo-promiscuous capture of real Enhanced ShockBurst
// (nRF24 ESB) frames. Hardware CRC is disabled and every candidate is
// validated in software against its own CRC-16, so only genuine over-the-air
// packets are reported. The attack carrier TX path is separate, below.
struct Frame {
  uint8_t radio;        // receiver index 0-2 that heard it
  uint8_t channel;      // 0-125 (2400 + channel MHz)
  uint8_t rate;         // on-air data rate in Mbps (1 or 2)
  uint8_t pid;          // 2-bit ESB packet id
  uint8_t length;       // payload length in bytes (0-23)
  uint8_t addr[5];      // 5-byte device address, most significant first
  uint8_t data[32];     // captured payload bytes (first `length` valid)
};
using FrameHandler = void (*)(const Frame &);
int startSniffer();
// Transmit-side (attacks). CW carrier follows the ESP32-BlueJammer sequence
// recovered from its .bin: 1 Mbps, max PA, CONT_WAVE + PLL_LOCK, CE gated.
// The bus stays SPI3; only CE/CSN differ per radio. No RX is active here.
int startCarrierTx();
void setCarrierChannel(int radio, uint8_t channel, bool chirp = true);
// Widen the CW carrier to 2 Mbps GFSK (better match for BLE's 2 MHz channels).
void setCarrierRate2M();
// BlueJammer's exact CW value: CONT_WAVE|PLL_LOCK|1 Mbps|max PA (0x97).
void setCarrierRate1M();
int carrierRadio(int slot); // physical 0-2 for a live TX slot, or -1
void stopCarrierTx();
// Packet TX (packet flood / MouseJack inject). Both use the normal ESB
// packet engine, not CONT_WAVE, and leave the radio in TX mode.
int startPacketFlood(int radio, uint8_t channel, const uint8_t *payload, uint8_t len);
void stopPacketFlood();
bool sendEsb(int radio, uint8_t channel, const uint8_t addr[5],
             const uint8_t *payload, uint8_t len);

// Diagnostics self-test. Each detected radio transmits a known packet in turn
// while the others listen on the same address and channel. present[i] reports
// which of the three modules were detected; heard[t][r] is set when radio r
// received radio t's test packet (r != t). Returns the number detected. Blocks
// for a few tens of ms and leaves every radio powered down, so only call it
// when the bus is idle (never mid-sniff or mid-TX).
int selfTest(bool present[3], bool heard[3][3]);

void pollSniffer(FrameHandler handler);

// Exposed for host testing: reconstruct and CRC-validate one 32-byte capture.
bool decodeFrame(const uint8_t *buffer, Frame &out);
}
