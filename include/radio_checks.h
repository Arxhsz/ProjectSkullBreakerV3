#pragma once

void prepareSpiPins();
void checkRadios(bool boot);

#include <stdint.h>
namespace rx24 {
constexpr int channels = 126;
int start();
void stop();
using HitHandler = void (*)(int channel, int radio, uint32_t now);
void sample(uint16_t *hits, uint16_t *counts, HitHandler onHit = nullptr);

// Receive-only pseudo-promiscuous capture of real Enhanced ShockBurst
// (nRF24 ESB) frames. Hardware CRC is disabled and every candidate is
// validated in software against its own CRC-16, so only genuine over-the-air
// packets are reported. No transmit path exists.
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
void pollSniffer(FrameHandler handler);

// Exposed for host testing: reconstruct and CRC-validate one 32-byte capture.
bool decodeFrame(const uint8_t *buffer, Frame &out);
}
