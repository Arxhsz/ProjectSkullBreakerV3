#pragma once

void prepareSpiPins();
void checkRadios(bool boot);

#include <stdint.h>
namespace rx24 {
constexpr int channels = 126;
int start(bool testFrames = false);
using TestFrameHandler = void (*)(uint8_t radio, uint8_t channel, uint8_t mode,
                                  uint32_t sequence, uint32_t uptime);
void pollTestFrames(TestFrameHandler handler);
void stop();
using HitHandler = void (*)(int channel, int radio, uint32_t now);
void sample(uint16_t *hits, uint16_t *counts, HitHandler onHit = nullptr);
}
