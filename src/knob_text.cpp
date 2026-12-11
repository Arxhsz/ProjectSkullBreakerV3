#include "knob_text.h"
#include "ui_kit.h"
#include <string.h>

namespace {
constexpr int COLUMNS = 10, CHARACTER_KEYS = 40, KEY_COUNT = 46;
constexpr const char *PAGES[] = {
    "abcdefghijklmnopqrstuvwxyz0123456789 .-_",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .-_",
    "!#$%&'()+,;=@[]^`{}~0123456789       .-_"};
constexpr const char *ACTIONS[] = {"ABC", "<", ">", "Erase", "Clear", "Done"};
}

void KnobText::begin(char *buffer, size_t size) {
  text = buffer;
  capacity = size;
  cursor = strlen(text);
  key = page = 0;
}

void KnobText::move(int steps) {
  key = ((key + steps) % KEY_COUNT + KEY_COUNT) % KEY_COUNT;
}

bool KnobText::press() {
  switch (key - CHARACTER_KEYS) {
    case 0: page = (page + 1) % 3; return false;
    case 1:
      if (cursor) do { --cursor; } while (cursor && (static_cast<unsigned char>(text[cursor]) & 0xC0) == 0x80);
      return false;
    case 2:
      if (text[cursor]) do { ++cursor; } while ((static_cast<unsigned char>(text[cursor]) & 0xC0) == 0x80);
      return false;
    case 3:
      if (cursor) {
        size_t first = cursor - 1;
        while (first && (static_cast<unsigned char>(text[first]) & 0xC0) == 0x80) --first;
        memmove(text + first, text + cursor, strlen(text + cursor) + 1);
        cursor = first;
      }
      return false;
    case 4: text[0] = 0; cursor = 0; return false;
    case 5: return true;
  }
  const char *keys = PAGES[page];
  if (key < static_cast<int>(strlen(keys)) && strlen(text) + 1 < capacity) {
    memmove(text + cursor + 1, text + cursor, strlen(text + cursor) + 1);
    text[cursor++] = keys[key];
  }
  return false;
}

void KnobText::draw(const char *title) const {
  kit::header(title, "Hold knob to accept");
  const auto &p = kit::pal();
  const int y = kit::contentTop();
  constexpr int maxChars = 31;
  const size_t first = cursor > 24 ? cursor - 24 : 0;
  char line[maxChars + 1];
  snprintf(line, sizeof line, "%s", text + first);
  rd::fillRoundRect(14, y + 3, 292, 42, 8, p.surf);
  rd::strokeRoundRect(14, y + 3, 292, 42, 8, 1, p.border);
  rd::text(FONT_MONO, 24, y + 15, line, p.text);
  line[cursor - first] = 0;
  const int caret = 24 + rd::textWidth(FONT_MONO, line);
  rd::fillRect(caret, y + 32, 7, 2, kit::ink());
  for (int i = 0; i < KEY_COUNT; ++i) {
    const bool action = i >= CHARACTER_KEYS;
    const int col = action ? i - CHARACTER_KEYS : i % COLUMNS;
    const int row = action ? 4 : i / COLUMNS;
    const int width = action ? 47 : 27;
    const int x = (action ? 13 : 12) + col * (width + 3);
    const int ky = y + 64 + row * 39;
    const char *keys = PAGES[page];
    char glyph[2] = {i < static_cast<int>(strlen(keys)) ? keys[i] : ' ', 0};
    const char *label = action ? (i == CHARACTER_KEYS && page == 1 ? "#+=" :
        i == CHARACTER_KEYS && page == 2 ? "abc" : ACTIONS[col]) : glyph;
    if (!action && glyph[0] == ' ') label = "SP";
    rd::fillRoundRect(x, ky, width, 33, 5, i == key ? p.surfSel : p.surf);
    if (i == key) rd::strokeRoundRect(x, ky, width, 33, 5, 1, kit::ink());
    rd::textCentered(action ? kit::fSmall() : kit::fBody(), x + width / 2, ky + 8, label, p.text);
  }
  kit::footer("key", "enter", true);
}
