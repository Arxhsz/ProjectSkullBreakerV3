#include <Arduino.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include "apps.h"
#include "knob_text.h"
#include "radio_snapshot.h"
#include "storage.h"
#include "ui_kit.h"

namespace {
constexpr int MAX_ENTRIES = 96;
constexpr uint32_t DOUBLE_PRESS_MS = 320;
enum class Screen { Browse, Batch, BatchActions, Edit, Conflict, Confirm, Snapshot, View };
Screen current;
bool more, marked[MAX_ENTRIES], tapPending;
uint32_t lastTap;
char renameText[STORAGE_NAME_BYTES];
String folder;
DirEntry *entries;
int count, selected, top, option, optionTop, page, renameIndex;
KnobText keyboard;
RadioSnapshot snapshots[2];
char snapshotNames[2][41];
Screen snapshotReturn;
int snapshotCount, snapshotChannel;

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

enum class BatchAction { Delete, Rename, Compare, Marks };

int batchActions(int total, BatchAction (&actions)[3]) {
  int n = 0;
  bool canCompare = total == 2;
  if (canCompare) {
    for (int i = 0; i < count; ++i)
      if (marked[i] && (entries[i].dir || !isRadioSnapshot(entries[i].name))) canCompare = false;
  }
  if (total) actions[n++] = BatchAction::Delete;
  if (total == 1) actions[n++] = BatchAction::Rename;
  if (canCompare) actions[n++] = BatchAction::Compare;
  actions[n++] = BatchAction::Marks;
  return n;
}

int batchOptionCount(int total) {
  BatchAction actions[3];
  return batchActions(total, actions);
}

void drawBatchActions(int total) {
  const auto &p = kit::pal();
  char deleteLabel[24];
  snprintf(deleteLabel, sizeof deleteLabel, "Delete (%d)", total);
  BatchAction actions[3];
  const int options = batchActions(total, actions);
  for (int i = 0; i < options; ++i) {
    const char *label = "";
    switch (actions[i]) {
      case BatchAction::Delete: label = deleteLabel; break;
      case BatchAction::Rename: label = "Rename"; break;
      case BatchAction::Compare: label = "Compare"; break;
      case BatchAction::Marks: label = total == count ? "Clear all" : "Select all"; break;
    }
    const int x = 16 + i * 98;
    rd::fillRoundRect(x, 68, 92, 20, 4, i == option ? kit::ink() : p.surf);
    rd::textCentered(kit::fSmall(), x + 46, 71, label, i == option ? p.bg : p.text);
  }
}

void snapshotValue(char (&out)[28], uint32_t a, uint32_t b) {
  if (snapshotCount == 2) snprintf(out, sizeof out, "%lu / %lu", (unsigned long)a, (unsigned long)b);
  else snprintf(out, sizeof out, "%lu", (unsigned long)a);
}

void signalText(char (&out)[10], int rssi) {
  if (rssi) snprintf(out, sizeof out, "%d", rssi);
  else snprintf(out, sizeof out, "--");
}

void channelRateText(char (&out)[16], const RadioSnapshot &s) {
  const auto &sample = s.channels[snapshotChannel];
  if (sample.listenMs) snprintf(out, sizeof out, "%lu", (unsigned long)snapshotRate(sample));
  else snprintf(out, sizeof out, "--");
}

void drawSnapshot() {
  const bool wifi = snapshots[0].kind == RadioKind::Wifi;
  const bool comparing = snapshotCount == 2;
  kit::header(wifi ? "WiFi snapshot" : "Bluetooth snapshot", comparing ? "Comparing A / B" : snapshotNames[0]);
  int y = kit::contentTop();
  const auto &p = kit::pal();
  if (comparing) {
    char name[49], fitted[49];
    for (int i = 0; i < 2; ++i) {
      snprintf(name, sizeof name, "%c  %.40s", 'A' + i, snapshotNames[i]);
      rd::text(kit::fSmall(), 16, y + 2 + i * 20,
          kit::fit(kit::fSmall(), name, rd::W - 32, fitted, sizeof fitted), p.text2);
    }
    y += 48;
  }
  const auto &a = snapshots[0], &b = snapshots[1];
  char values[5][28];
  const char *keys[] = {wifi ? "Access points" : "Addresses", wifi ? "Frames" : "Reports", "Strongest dBm",
      wifi ? "Frames per second" : "Connectable", "Channel"};
  snapshotValue(values[0], a.devices, b.devices);
  snapshotValue(values[1], a.reports, b.reports);
  char firstSignal[10], secondSignal[10];
  signalText(firstSignal, a.strongestDbm);
  signalText(secondSignal, b.strongestDbm);
  if (comparing) snprintf(values[2], sizeof values[2], "%s / %s", firstSignal, secondSignal);
  else snprintf(values[2], sizeof values[2], "%s", firstSignal);
  if (wifi) {
    char rateA[16], rateB[16];
    channelRateText(rateA, a);
    channelRateText(rateB, b);
    if (comparing) snprintf(values[3], sizeof values[3], "%.10s / %.10s", rateA, rateB);
    else snprintf(values[3], sizeof values[3], "%s", rateA);
    snprintf(values[4], sizeof values[4], "%d", snapshotChannel);
  } else snapshotValue(values[3], a.connectable, b.connectable);
  kit::infoTable(y, keys, values, wifi ? 5 : 4, 0);
  kit::footer(wifi ? "channel" : nullptr, nullptr, true);
}

bool loadSnapshot(int index, int target) {
  const auto &entry = entries[index];
  if (!readRadioSnapshot(folder.c_str(), entry.name, snapshots[target])) {
    uiToast("!Cannot read radio snapshot", ICON_SD);
    return false;
  }
  snprintf(snapshotNames[target], sizeof snapshotNames[target], "%.40s", entry.name);
  return true;
}

void openSnapshots(int single = -1) {
  snapshotReturn = current;
  snapshotCount = 0;
  memset(snapshots, 0, sizeof snapshots);
  if (single >= 0) {
    if (!loadSnapshot(single, snapshotCount)) return;
    ++snapshotCount;
  } else {
    for (int i = 0; i < count && snapshotCount < 2; ++i) {
      if (!marked[i]) continue;
      if (!loadSnapshot(i, snapshotCount)) return;
      ++snapshotCount;
    }
    if (snapshotCount != 2 || snapshots[0].kind != snapshots[1].kind) {
      uiToast("!Choose two snapshots of the same radio", ICON_SD);
      return;
    }
  }

  snapshotChannel = 1;
  for (int ch = 1; ch <= WIFI_MAX_CHANNEL; ++ch) {
    if (!snapshots[0].channels[ch].listenMs && !snapshots[1].channels[ch].listenMs) continue;
    snapshotChannel = ch;
    break;
  }
  current = Screen::Snapshot;
}

// ---- Text file viewer (txt, csv, json, logs, code, ...) ------------------
// Reads up to VIEW_MAX_BYTES of a file into PSRAM and shows it as wrapped,
// scrollable monospace lines. Binary files are detected and declined so the
// caller can fall back to the rename/delete actions instead.
constexpr int VIEW_MAX_BYTES = 64 * 1024;
constexpr int VIEW_MAX_LINES = 6000;
char *viewBuf;
int32_t *viewOff;
int16_t *viewSpan;
int viewLen, viewLineCount, viewScroll, viewRows, viewCols;
char viewName[STORAGE_NAME_BYTES];
uint32_t viewSize;
bool viewTruncated;

void viewPath(char *out, int n, const char *name) {
  if (folder == "/") snprintf(out, n, "/%s", name);
  else snprintf(out, n, "%s/%s", folder.c_str(), name);
}

bool looksBinary(const uint8_t *d, int n) {
  const int lim = n < 512 ? n : 512;
  int bad = 0;
  for (int i = 0; i < lim; ++i) {
    const uint8_t c = d[i];
    if (c == 0) return true;                 // NUL byte => binary
    if (c < 9 || (c > 13 && c < 32)) ++bad;  // control chars (not tab/CR/LF/VT/FF)
  }
  return lim && bad * 100 / lim > 10;        // >10% control bytes => binary
}

void buildViewLines() {
  viewLineCount = 0;
  int i = 0;
  while (i < viewLen && viewLineCount < VIEW_MAX_LINES) {
    const int start = i;
    int cols = 0;
    while (i < viewLen && viewBuf[i] != '\n' && cols < viewCols) { ++i; ++cols; }
    viewOff[viewLineCount] = start;
    viewSpan[viewLineCount] = (int16_t)(i - start);
    ++viewLineCount;
    if (i < viewLen && viewBuf[i] == '\n') ++i; // consume the newline
  }
}

void closeViewer() {
  if (viewBuf) { heap_caps_free(viewBuf); viewBuf = nullptr; }
  if (viewOff) { heap_caps_free(viewOff); viewOff = nullptr; }
  if (viewSpan) { heap_caps_free(viewSpan); viewSpan = nullptr; }
}

bool openViewer(int index) {
  const auto &entry = entries[index];
  char path[STORAGE_NAME_BYTES + 16];
  viewPath(path, sizeof path, entry.name);
  File f = SD.open(path, FILE_READ);
  if (!f) { uiToast("!Can't open file", ICON_SD); return false; }
  if (f.isDirectory()) { f.close(); return false; }

  if (!viewBuf) viewBuf = static_cast<char *>(
      heap_caps_malloc(VIEW_MAX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!viewOff) viewOff = static_cast<int32_t *>(
      heap_caps_malloc(VIEW_MAX_LINES * sizeof(int32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!viewSpan) viewSpan = static_cast<int16_t *>(
      heap_caps_malloc(VIEW_MAX_LINES * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!viewBuf || !viewOff || !viewSpan) {
    f.close(); closeViewer(); uiToast("!Memory unavailable", ICON_SD); return false;
  }

  const int read = f.read((uint8_t *)viewBuf, VIEW_MAX_BYTES);
  f.close();
  viewLen = read > 0 ? read : 0;
  viewSize = entry.size;
  viewTruncated = (uint32_t)viewLen < entry.size;

  if (looksBinary((const uint8_t *)viewBuf, viewLen)) { closeViewer(); return false; }

  const int cw = max(1, rd::textWidth(FONT_MONO, "0"));
  viewCols = max(8, (rd::W - 24) / cw);
  buildViewLines();
  viewScroll = 0;
  const int lh = rd::lineHeight(FONT_MONO) + 3;
  viewRows = max(1, (kit::contentBottom() - kit::contentTop()) / lh);
  snprintf(viewName, sizeof viewName, "%s", entry.name);
  current = Screen::View;
  return true;
}

void drawView() {
  const auto &p = kit::pal();
  char sub[56], sz[20];
  formatBytes(viewSize, sz, sizeof sz);
  snprintf(sub, sizeof sub, "%s%s  |  turn to scroll", sz, viewTruncated ? "  (preview)" : "");
  kit::header(viewName, sub);
  if (viewLineCount == 0) {
    kit::message(ICON_FILE, "Empty file", nullptr, kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  const int top = kit::contentTop();
  const int lh = rd::lineHeight(FONT_MONO) + 3;
  for (int r = 0; r < viewRows && viewScroll + r < viewLineCount; ++r) {
    const int idx = viewScroll + r;
    const int o = viewOff[idx], span = viewSpan[idx];
    char tmp[192];
    int k = 0;
    for (int j = 0; j < span && k < (int)sizeof tmp - 1; ++j) {
      char c = viewBuf[o + j];
      if (c == '\r') continue;
      if (c == '\t') c = ' ';
      tmp[k++] = (c >= 32 && c < 127) ? c : '.';
    }
    tmp[k] = 0;
    rd::text(FONT_MONO, 12, top + r * lh, tmp, p.text);
  }
  kit::footer("scroll", nullptr, true);
}

void draw() {
  switch (current) {
    case Screen::View: drawView(); return;
    case Screen::Snapshot: drawSnapshot(); return;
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
      "open" : isRadioSnapshot(entries[index].name) ? "view" : "open", true);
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
      } else if (!entries[index].dir && isRadioSnapshot(entries[index].name)) {
        openSnapshots(index);
      } else if (!entries[index].dir) {
        // Text files open in the viewer; binary files fall back to actions.
        if (!openViewer(index)) { startBatch(); showBatchActions(true); }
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
      BatchAction actions[3];
      batchActions(total, actions);
      switch (actions[option]) {
        case BatchAction::Delete: current = Screen::Confirm; break;
        case BatchAction::Rename: startRename(); break;
        case BatchAction::Compare: openSnapshots(); break;
        case BatchAction::Marks:
          for (int i = 0; i < count; ++i) marked[i] = total != count;
          current = Screen::Batch;
          break;
      }
      return;
    }
    case Screen::Edit:
      if (keyboard.press()) renameItem(RenameMode::Check);
      return;
    case Screen::Conflict: renameItem(option == 0 ? RenameMode::KeepBoth : RenameMode::ReplaceFile); return;
    case Screen::Confirm: erase(); return;
    case Screen::Snapshot: return;
    case Screen::View: return;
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
    case Screen::View:
      viewScroll = constrain(viewScroll + steps * 3, 0, max(0, viewLineCount - viewRows));
      return;
    case Screen::Snapshot:
      if (snapshots[0].kind == RadioKind::Wifi)
        snapshotChannel = constrain(snapshotChannel + steps, 1, WIFI_MAX_CHANNEL);
      return;
  }
}

bool back() {
  switch (current) {
    case Screen::View: closeViewer(); current = Screen::Browse; return true;
    case Screen::Snapshot: current = snapshotReturn; return true;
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
