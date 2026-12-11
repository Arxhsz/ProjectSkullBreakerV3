#pragma once
#include <stdint.h>

// Pass the address in network byte order. BLE callers must also pass the
// controller's random-address flag; random BLE addresses can resemble an OUI.
const char *macVendor(const uint8_t address[6], bool bleRandom = false);
const char *bleCompanyName(uint16_t companyId); // nullptr if the ID is unassigned

int bleCompanyCount();
const char *bleCompanyAt(int index, uint16_t &id);
