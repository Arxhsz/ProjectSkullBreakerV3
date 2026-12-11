#include <Arduino.h>
#include <esp_heap_caps.h>
#include "apps.h"
#include "knob_text.h"
#include "storage.h"
#include "ui_kit.h"

namespace {
constexpr int MAX_ENTRIES = 96;
enum class Screen { Browse, Batch, Actions, Edit, Conflict, Confirm };
Screen current;
bool batchActions, more, marked[MAX_ENTRIES];
char renameText[STORAGE_NAME_BYTES];
String folder;
DirEntry *entries;
int count, selected, top, option, optionTop, page;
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
  batchActions = false;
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
  if (current == Screen::Batch) {
    if (marked[index]) row.trail = kit::TR_CHECK;
  } else if (entry.dir) {
    row.trail = kit::TR_CHEVRON;
  }
  if (!entry.dir) {
    static char size[20];
    formatBytes(entry.size, size, sizeof size);
    row.value = size;
  }
}

void actionsRow(int index, kit::Row &row) {
  static const char *const single[] = {"Rename", "Select multiple", "Delete"};
  static const char *const batch[] = {"Delete selected", "Select all shown", "Clear selection"};
  static const char *const conflict[] = {"Keep both", "Replace file"};
  row.label = current == Screen::Conflict ? conflict[index] :
      batchActions ? batch[index] : single[index];
  if (current == Screen::Conflict)
    row.sub = index == 0 ? "Add a number before the extension" : "Overwrite the existing file";
  row.trail = kit::TR_CHEVRON;
}

void draw() {
  switch (current) {
    case Screen::Edit: keyboard.draw("Rename"); return;
    case Screen::Confirm: {
      const int total = batchActions ? markedCount() : 1;
      bool includesFolder = false;
      for (int i = 0; i < count; ++i)
        if ((batchActions ? marked[i] : i == selected) && entries[i].dir) includesFolder = true;
      char title[32];
      snprintf(title, sizeof title, "Delete %d item%s?", total, total == 1 ? "" : "s");
      kit::header("Delete from SD", batchActions ? folder.c_str() : entries[selected].name);
      kit::message(ICON_SD, title, includesFolder ? "Includes folder contents" : nullptr, kit::ink());
      kit::footer(nullptr, "delete", true);
      return;
    }
    case Screen::Actions:
    case Screen::Conflict:
      kit::header(current == Screen::Conflict ? "Name already exists" : "File actions",
          current == Screen::Conflict ? renameText : batchActions ? folder.c_str() : entries[selected].name);
      kit::list(option, optionTop, current == Screen::Conflict ? 2 : 3, actionsRow);
      kit::footer("move", "select", true);
      return;
    default: break;
  }
  const bool batch = current == Screen::Batch;
  char summary[54];
  if (batch) snprintf(summary, sizeof summary, "%d selected  |  hold knob for actions", markedCount());
  else if (more || page) snprintf(summary, sizeof summary, "%.28s  |  page %d", folder.c_str(), page + 1);
  else snprintf(summary, sizeof summary, "%.26s  |  hold knob for actions", folder.c_str());
  kit::header(batch ? "Select files" : "Files", summary);
  if (count <= 0) {
    kit::message(ICON_SD, count == 0 ? "Empty folder" : !entries ? "Memory unavailable" :
        storageInfo().mounted ? "Can't open folder" : "No card mounted", nullptr, kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  kit::list(selected, top, visibleCount(), row);
  const int index = entryIndex();
  kit::footer("move", batch ? "mark" : index < 0 || index >= count || entries[index].dir ?
      "open" : "actions", true);
}

void openActions(bool batch) {
  if (count <= 0) return;
  if (!batch) {
    const int index = entryIndex();
    if (index < 0 || index >= count) return;
    selected = index;
  }
  batchActions = batch;
  option = optionTop = 0;
  current = Screen::Actions;
}

void renameItem(RenameMode mode) {
  const auto result = storageRename(folder.c_str(), entries[selected].name, renameText, mode);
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
  int removed = 0, total = batchActions ? markedCount() : 1;
  uiBusy("Deleting SD items");
  for (int i = 0; i < count; ++i) {
    if (batchActions ? marked[i] : i == selected)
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
        openActions(false);
      } else {
        if (!folder.endsWith("/")) folder += '/';
        folder += entries[index].name;
        page = 0;
        load(true);
      }
      return;
    }
    case Screen::Batch:
      marked[selected] = !marked[selected];
      return;
    case Screen::Actions:
      if (batchActions) {
        if (option == 0) {
          if (markedCount()) current = Screen::Confirm;
          else uiToast("Select items first");
        } else {
          memset(marked, option == 1, sizeof marked);
          current = Screen::Batch;
        }
      } else if (option == 0) {
        snprintf(renameText, sizeof renameText, "%s", entries[selected].name);
        keyboard.begin(renameText, sizeof renameText);
        current = Screen::Edit;
      } else if (option == 1) {
        marked[selected] = true;
        current = Screen::Batch;
      } else current = Screen::Confirm;
      return;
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
      if (count > 0) kit::moveList(steps, selected, top, count, row);
      return;
    case Screen::Actions: option = constrain(option + steps, 0, 2); return;
    case Screen::Conflict: option = constrain(option + steps, 0, 1); return;
    case Screen::Edit: keyboard.move(steps); return;
    case Screen::Confirm: return;
  }
}

bool back() {
  switch (current) {
    case Screen::Edit: current = Screen::Actions; return true;
    case Screen::Conflict: current = Screen::Edit; return true;
    case Screen::Confirm: current = Screen::Actions; return true;
    case Screen::Actions:
      current = batchActions ? Screen::Batch : Screen::Browse;
      selected += previousRow();
      return true;
    case Screen::Batch:
      memset(marked, 0, sizeof marked);
      current = Screen::Browse;
      selected += previousRow();
      return true;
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
  if (current == Screen::Browse || current == Screen::Batch) openActions(current == Screen::Batch);
  else if (current == Screen::Edit) renameItem(RenameMode::Check);
}

bool awake() { return current != Screen::Browse; }
}

void filesAppStorageChanged() { reopen(); }

const AppSpec FILES_APP = {reopen, nullptr, draw, nullptr, move, press, back, awake, hold};
