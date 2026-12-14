// USB Rubber Ducky support: native-USB HID keyboard + DuckyScript parser.
#pragma once
#include <stdint.h>

namespace usbDucky {

// Start the TinyUSB HID keyboard (native USB port, GPIO19/20).
bool begin();
bool ready();

// True once a host has enumerated our HID interface (USB plugged in).
bool hostConnected();

// Type a DuckyScript .txt from the SD card. Waits for the USB host first.
// `status` is called with the current line and progress 0..100. BOOT aborts.
bool runFile(const char *path, void (*status)(const char *msg, int pct) = nullptr);
void stop();

} // namespace usbDucky
