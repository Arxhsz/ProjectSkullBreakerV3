#include <Arduino.h>
#include <esp_heap_caps.h>
#include "apps.h"
#include "knob_text.h"
#include "storage.h"
#include "ui_kit.h"

namespace {
constexpr int MAX_ENTRIES = 96;
constexpr uint32_t DOUBLE_PRESS_MS = 320;
enum class Screen { Browse, Batch, BatchActions, Edit, Conflict, Confirm };
Screen current;
bool more, marked[MAX_ENTRIES], tapPending;
uint32_t lastTap;
char renameText[STORAGE_NAME_BYTES];
String folder;
DirEntry *entries;
int count, selected, top, option, optionTop, page, renameIndex;
KnobText keyboard;

int markedCount() {
  int total = 0;
  for (int i = 0; i < count; ++i) total += marked[i];
  return total;
}

void load(bool reset) {
  if (!entries) entries = static_cast<DirEntry *>(
      heap_caps_malloc(MAX_ENTRIES * sizeof(DirEntry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  count = entries ? storageList(folder.c_str(), entries, MAX_ENTRIES, &more, page * MAX_ENTRIES) : -1;
  if (!count && page > 0) {
    --page;
    count = storageList(folder.c_str(), entries, MAX_ENTRIES, &more, page * MAX_ENTRIES);
  }
  if (reset) selected = top = 0;
  else selected = constrain(selected, 0, max(0, count - 1)) + (page > 0);
  memset(marked, 0, sizeof marked);
  tapPending = false;
  current = Screen::Browse;
}

void reopen() {
  folder = "/";
  page = 0;
  load(true);
}

int previousRow() { return current == Screen::Browse && page > 0; }
int visibleCount() { return count + previousRow() + (current == Screen::Browse && more); }
int entryIndex() { return selected - previousRow(); }

void row(int index, kit::Row &row) {
  index -= previousRow();
  if (index < 0 || index >= count) {
    row.label = index < 0 ? "Previous page" : "Next page";
    row.trail = kit::TR_CHEVRON;
    return;
  }
  const auto &entry = entries[index];
  row.label = entry.name;
  row.icon = entry.dir ? ICON_FOLDER : ICON_FILE;
  if (current == Screen::Batch || current == Screen::BatchActions) {
    row.trail = marked[index] ? kit::TR_BOX_CHECK : kit::TR_BOX;
  } else if (entry.dir) {
    row.trail = kit::TR_CHEVRON;
  }
  if (!entry.dir) {
    static char size[20];
    formatBytes(entry.size, size, sizeof size);
    row.value = size;
  }
}

void conflictRow(int index, kit::Row &row) {
  row.label = index == 0 ? "Keep both" : "Replace file";
  row.sub = index == 0 ? "Add a number before the extension" : "Overwrite the existing file";
  row.trail = kit::TR_CHEVRON;
}

int batchOptionCount(int total) {
  return 1 + (total > 0) + (total == 1);
}

void drawBatchActions(int total) {
  const auto &p = kit::pal();
  char deleteLabel[24];
  snprintf(deleteLabel, sizeof deleteLabel, "Delete (%d)", total);
  const int options = batchOptionCount(total);
  for (int i = 0; i < options; ++i) {
    const char *label = i == options - 1 ? (total == count ? "Clear all" : "Select all") :
                        i == 0 ? deleteLabel : "Rename";
    const int x = 16 + i * 98;
    rd::fillRoundRect(x, 68, 92, 20, 4, i == option ? kit::ink() : p.surf);
    rd::textCentered(kit::fSmall(), x + 46, 71, label, i == option ? p.bg : p.text);
  }
}

void draw() {
  switch (current) {
    case Screen::Edit: keyboard.draw("Rename"); return;
    case Screen::Confirm: {
      const int total = markedCount();
      bool includesFolder = false;
      for (int i = 0; i < count; ++i)
        if (marked[i] && entries[i].dir) includesFolder = true;
      char title[32];
      snprintf(title, sizeof title, "Delete %d item%s?", total, total == 1 ? "" : "s");
      kit::header("Delete from SD", folder.c_str());
      kit::message(ICON_SD, title, includesFolder ? "Includes folder contents" : nullptr, kit::ink());
      kit::footer(nullptr, "delete", true);
      return;
    }
    case Screen::Conflict:
      kit::header("Name already exists", renameText);
      kit::list(option, optionTop, 2, conflictRow);
      kit::footer("move", "select", true);
      return;
    default: break;
  }
  const bool actions = current == Screen::BatchActions;
  const bool batch = current == Screen::Batch || actions;
  const int total = batch ? markedCount() : 0;
  char summary[54];
  if (batch) snprintf(summary, sizeof summary, "%d checked  |  double press for actions", total);
  else if (more || page) snprintf(summary, sizeof summary, "%.28s  |  page %d", folder.c_str(), page + 1);
  else snprintf(summary, sizeof summary, "%.26s  |  hold knob to select", folder.c_str());
  kit::header("Files", actions ? nullptr : summary);
  if (actions) drawBatchActions(total);
  if (count <= 0) {
    kit::message(ICON_SD, count == 0 ? "Empty folder" : !entries ? "Memory unavailable" :
        storageInfo().mounted ? "Can't open folder" : "No card mounted", nullptr, kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  kit::list(selected, top, visibleCount(), row);
  const int index = entryIndex();
  kit::footer(actions ? (batchOptionCount(total) > 1 ? "action" : nullptr) : "move", actions ? "select" : batch ? "check" : index < 0 || index >= count || entries[index].dir ?
      "open" : "actions", true);
}

void startBatch() {
  const int index = entryIndex();
  if (index < 0 || index >= count) return;
  selected = index;
  marked[selected] = true;
  tapPending = false;
  current = Screen::Batch;
}

void leaveBatch() {
  memset(marked, 0, sizeof marked);
  tapPending = false;
  current = Screen::Browse;
  selected += previousRow();
}

void showBatchActions(bool preferRename = false) {
  const int total = markedCount();
  option = preferRename && total == 1 ? 1 : 0;
  current = Screen::BatchActions;
}

void startRename() {
  if (markedCount() != 1) return;
  for (renameIndex = 0; !marked[renameIndex]; ++renameIndex) {}
  snprintf(renameText, sizeof renameText, "%s", entries[renameIndex].name);
  keyboard.begin(renameText, sizeof renameText);
  current = Screen::Edit;
}

void renameItem(RenameMode mode) {
  const auto result = storageRename(folder.c_str(), entries[renameIndex].name, renameText, mode);
  if (result == RenameResult::Exists) {
    option = optionTop = 0;
    current = Screen::Conflict;
    return;
  }
  if (result == RenameResult::Invalid || result == RenameResult::Failed) {
    current = Screen::Edit;
    uiToast(result == RenameResult::Invalid ? "!Invalid FAT filename" : "!Rename failed");
    return;
  }
  load(false);
  uiToast(result == RenameResult::Ok ? "Name updated" : "!Check SB3 rename backup", ICON_SD);
}

void erase() {
  int removed = 0, total = markedCount();
  uiBusy("Deleting SD items");
  for (int i = 0; i < count; ++i) {
    if (marked[i])
      removed += storageDelete(folder.c_str(), entries[i].name);
  }
  load(false);
  char msg[40];
  snprintf(msg, sizeof msg, "%sDeleted %d of %d", removed == total ? "" : "!", removed, total);
  uiToast(msg, ICON_SD);
}

void press() {
  switch (current) {
    case Screen::Browse: {
      if (count <= 0) return;
      const int index = entryIndex();
      if (index < 0 || index >= count) {
        page += index < 0 ? -1 : 1;
        load(true);
        if (index >= 0) selected = previousRow();
      } else if (!entries[index].dir) {
        startBatch();
        showBatchActions(true);
      } else {
        if (!folder.endsWith("/")) folder += '/';
        folder += entries[index].name;
        page = 0;
        load(true);
      }
      return;
    }
    case Screen::Batch: {
      const uint32_t now = millis();
      marked[selected] = !marked[selected];
      if (tapPending && now - lastTap <= DOUBLE_PRESS_MS) {
        // Undo the first click's implicit toggle by toggling it again.
        // Rotation, hold and leaving this view clear the pending double-click.
        tapPending = false;
        showBatchActions();
      } else {
        tapPending = true;
        lastTap = now;
      }
      return;
    }
    case Screen::BatchActions: {
      const int total = markedCount();
      if (option == batchOptionCount(total) - 1) {
        const bool markAll = total != count;
        for (int i = 0; i < count; ++i) marked[i] = markAll;
        current = Screen::Batch;
      } else if (option == 0) current = Screen::Confirm;
      else startRename();
      return;
    }
    case Screen::Edit:
      if (keyboard.press()) renameItem(RenameMode::Check);
      return;
    case Screen::Conflict: renameItem(option == 0 ? RenameMode::KeepBoth : RenameMode::ReplaceFile); return;
    case Screen::Confirm: erase(); return;
  }
}

void move(int steps) {
  switch (current) {
    case Screen::Browse:
      if (count > 0) selected = constrain(selected + steps, 0, visibleCount() - 1);
      return;
    case Screen::Batch:
      tapPending = false;
      if (count > 0) kit::moveList(steps, selected, top, count, row);
      return;
    case Screen::BatchActions:
      option = constrain(option + steps, 0, batchOptionCount(markedCount()) - 1);
      return;
    case Screen::Conflict: option = constrain(option + steps, 0, 1); return;
    case Screen::Edit: keyboard.move(steps); return;
    case Screen::Confirm: return;
  }
}

bool back() {
  switch (current) {
    case Screen::Edit: showBatchActions(true); return true;
    case Screen::Conflict: current = Screen::Edit; return true;
    case Screen::Confirm: showBatchActions(); return true;
    case Screen::BatchActions: current = Screen::Batch; return true;
    case Screen::Batch: leaveBatch(); return true;
    case Screen::Browse:
      if (folder == "/") return false;
      folder.remove(max(1, folder.lastIndexOf('/')));
      page = 0;
      load(true);
      return true;
  }
  return false;
}

void hold(int which) {
  if (which != 0) return;
  if (current == Screen::Browse) startBatch();
  else if (current == Screen::Batch || current == Screen::BatchActions || current == Screen::Confirm)
    leaveBatch();
  else if (current == Screen::Edit) renameItem(RenameMode::Check);
}

bool awake() { return current != Screen::Browse; }
}

void filesAppStorageChanged() { reopen(); }

const AppSpec FILES_APP = {reopen, nullptr, draw, nullptr, move, press, back, awake, hold};
