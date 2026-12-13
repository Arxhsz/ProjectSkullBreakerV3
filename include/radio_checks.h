#pragma once

void prepareSpiPins();
void checkRadios(bool boot);

#include <stdint.h>
namespace rx24 {
constexpr int channels = 126;
int start(bool diagnostic, int channel);
void stop();
void sample(uint16_t *hits, uint16_t *counts);
void pollPackets(int channel, void (*onPacket)(int radio, uint8_t source, uint8_t mode, uint64_t id));
}
