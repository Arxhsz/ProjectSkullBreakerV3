#include "mac_vendor.h"

extern const uint8_t vendorDb[] asm("_binary_assets_vendor_oui_dat_start");
extern const uint8_t companyDb[] asm("_binary_assets_ble_companies_dat_start");

namespace {
uint32_t readLittle(const uint8_t *p, int bytes) {
  uint32_t value = 0;
  for (int i = 0; i < bytes; ++i) value |= uint32_t(p[i]) << (i * 8);
  return value;
}

const char *findPrefix(const uint8_t *table, uint32_t count, int width,
                       uint64_t prefix, const char *names) {
  const int stride = width + 3;
  uint32_t lo = 0, hi = count;
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    const uint8_t *entry = table + mid * stride;
    const uint64_t key = readLittle(entry, 3) |
        (uint64_t(readLittle(entry + 3, width - 3)) << 24);
    if (key == prefix) return names + readLittle(entry + width, 3);
    if (key < prefix) lo = mid + 1;
    else hi = mid;
  }
  return nullptr;
}
}

const char *macVendor(const uint8_t address[6], bool bleRandom) {
  if (bleRandom) return "Random address";
  if (address[0] & 1) return "Unknown vendor";
  if (address[0] & 2) return "Local address";
  uint64_t mac = 0;
  for (int i = 0; i < 6; ++i) mac = (mac << 8) | address[i];
  if (!mac) return "Unknown vendor";

  const uint32_t count24 = readLittle(vendorDb, 4);
  const uint32_t count28 = readLittle(vendorDb + 4, 4);
  const uint32_t count36 = readLittle(vendorDb + 8, 4);
  const uint8_t *table24 = vendorDb + 12;
  const uint8_t *table28 = table24 + count24 * 6;
  const uint8_t *table36 = table28 + count28 * 7;
  const char *names = reinterpret_cast<const char *>(table36 + count36 * 8);
  if (const char *vendor = findPrefix(table36, count36, 5, mac >> 12, names)) return vendor;
  if (const char *vendor = findPrefix(table28, count28, 4, mac >> 20, names)) return vendor;
  if (const char *vendor = findPrefix(table24, count24, 3, mac >> 24, names)) return vendor;
  return "Unknown vendor";
}

const char *bleCompanyName(uint16_t companyId) {
  // V2's SBBLE01 table: each sorted record holds the ID and string offset.
  const uint8_t *table = companyDb + readLittle(companyDb + 20, 4);
  const char *names = reinterpret_cast<const char *>(companyDb + readLittle(companyDb + 24, 4));
  uint32_t lo = 0, hi = readLittle(companyDb + 16, 4);
  while (lo < hi) {
    const uint32_t mid = lo + (hi - lo) / 2;
    const uint8_t *row = table + mid * 8;
    const uint16_t id = readLittle(row, 2);
    if (id == companyId) return names + readLittle(row + 4, 4);
    if (id < companyId) lo = mid + 1;
    else hi = mid;
  }
  return nullptr;
}

int bleCompanyCount() { return readLittle(companyDb + 16, 4); }

const char *bleCompanyAt(int index, uint16_t &id) {
  const uint8_t *row = companyDb + readLittle(companyDb + 20, 4) + index * 8;
  id = readLittle(row, 2);
  return reinterpret_cast<const char *>(companyDb + readLittle(companyDb + 24, 4) +
                                        readLittle(row + 4, 4));
}
