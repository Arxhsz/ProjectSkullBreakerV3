#pragma once

// Software reconstruction and CRC validation of a raw nRF24 pseudo-promiscuous
// capture into a real Enhanced ShockBurst (ESB) frame. Pure computation with no
// hardware dependency, so radio_checks.cpp and the host test share one copy.
//
// Method and constants follow Bastille Networks' nrf-research-firmware
// (src/radio.c, GPL-3.0): a 2-byte sync lets the radio lock onto the ESB
// preamble with hardware CRC disabled; each 32-byte capture is then checked at
// two bit offsets (the 0xAA/0x55 preamble is a one-bit ambiguity) against its
// own CRC-16-CCITT (poly 0x1021, init 0xFFFF) over address + 9-bit packet
// control field + payload. Only a frame whose stored CRC matches is accepted.

#include <stdint.h>
#include "radio_checks.h"

// Update a CRC16-CCITT with 1-8 bits from a given byte (MSB first).
inline uint16_t esbCrcUpdate(uint16_t crc, uint8_t byte, uint8_t bits) {
  crc ^= uint16_t(byte) << 8;
  while (bits--) {
    if (crc & 0x8000) crc = uint16_t((crc << 1) ^ 0x1021);
    else crc = uint16_t(crc << 1);
  }
  return crc;
}

namespace rx24 {

// `buffer` is the 32 bytes read from R_RX_PAYLOAD with a 2-byte promiscuous
// sync address. Returns true and fills addr/pid/length/data when the capture
// reconstructs into a CRC-valid ESB frame. radio/channel/rate are left for the
// caller to set. The payload-byte ceiling is 32 - 9 = 23 for a 2-byte sync.
inline bool decodeFrame(const uint8_t *buffer, Frame &out) {
  uint8_t p[37] = {};
  for (int i = 0; i < 32; ++i) p[i] = buffer[i];

  for (int offset = 0; offset < 2; ++offset) {
    if (offset == 1) {
      // Shift the whole buffer right one bit to cover the preamble ambiguity.
      for (int x = 31; x >= 0; --x)
        p[x] = x ? uint8_t((p[x - 1] << 7) | (p[x] >> 1)) : uint8_t(p[x] >> 1);
    }

    const uint8_t len = p[5] >> 2;          // top 6 bits of the 9-bit PCF
    if (len > 23) continue;

    // Stored CRC: 16 bits starting at bit 1 of byte 6+len.
    uint16_t given = uint16_t((uint16_t(p[6 + len]) << 9) | (uint16_t(p[7 + len]) << 1));
    given = uint16_t((given << 8) | (given >> 8));
    if (p[8 + len] & 0x80) given |= 0x100;

    // CRC over address (5 bytes) + PCF (9 bits) + payload (len bytes).
    uint16_t crc = 0xFFFF;
    for (int x = 0; x < 6 + len; ++x) crc = esbCrcUpdate(crc, p[x], 8);
    crc = esbCrcUpdate(crc, p[6 + len] & 0x80, 1);
    crc = uint16_t((crc << 8) | (crc >> 8));

    if (crc != given) continue;

    for (int x = 0; x < 5; ++x) out.addr[x] = p[x];
    out.pid = p[5] & 0x03;
    out.length = len;
    for (int x = 0; x < len; ++x)
      out.data[x] = uint8_t((p[6 + x] << 1) | (p[7 + x] >> 7));
    for (int x = len; x < 32; ++x) out.data[x] = 0;
    return true;
  }
  return false;
}

} // namespace rx24
