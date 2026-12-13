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
}
