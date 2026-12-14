// USB Rubber Ducky support: native-USB HID keyboard + DuckyScript parser.
#pragma once
#include <stdint.h>

namespace usbDucky {

// Start the TinyUSB HID keyboard (native USB port, GPIO19/20).
bool begin();
bool ready();

// Type a DuckyScript .txt from the SD card. `status` is called with the
// current line so the UI can show progress. BOOT aborts.
bool runFile(const char *path, void (*status)(const char *msg) = nullptr);
void stop();

} // namespace usbDucky
