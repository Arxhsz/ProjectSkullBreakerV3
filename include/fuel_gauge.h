#pragma once
#include <stdint.h>

enum class GaugeState : uint8_t { Unavailable, NoReading, Ready };

struct FuelReading {
  GaugeState state = GaugeState::Unavailable;
  uint16_t millivolts = 0;
  uint8_t percent = 0;
  int32_t rateTenths = 0; // Estimated SOC change, 0.1 percentage points/hour
};

bool chargerInputPresent();
bool chargerInputChanged();
uint16_t fuelMinMv();
uint16_t fuelMaxMv();
void fuelGaugeReport();
void fuelGaugeBegin();
bool fuelGaugePoll(); // true when the displayed reading changed
const FuelReading &fuelGaugeReading();
