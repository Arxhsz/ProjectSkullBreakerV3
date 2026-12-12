#pragma once

void prepareSpiPins();
void checkRadios(bool boot);

#include <stdint.h>
namespace rx24 {
constexpr int channels = 126;
int start(bool diagnostic, int channel);
void stop();
void sample(uint16_t *hits, uint16_t *counts);
int diagnostics(int channel, uint32_t *perRadio);
}
