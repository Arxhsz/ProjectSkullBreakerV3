# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-12
**Last updated by:** Claude (Opus 4.8)
**Project phase:** Core peripherals, UI, WiFi and BLE diagnostics
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## Latest (2026-12-13, Claude) — WiFi/BLE packet capture + jammer detector
- **Three new receive-only tools, flashed and VERIFIED on COM11 with real
  packets** (2026-12-13): WiFi capture pulled live probe-requests with OUI
  vendors (Sonos) and correct frame decode; BLE capture pulled 700+ real
  advertisements (Apple, Govee) with names/event types; jammer read "Band clear".
  SD save confirmed for both (toasts). Radio handoff verified: WiFi -> nRF24 ->
  BLE in one boot with no crash.
  - **WiFi > Sniffers > Packet capture** — raw 802.11 frames to PCAP
    (DLT_IEEE802_11, opens in Wireshark) + CSV, under /wifi/captures.
  - **Bluetooth > Sniffers > Packet capture** — advertising packets to a
    reconstructed PCAP (DLT 256, btle dissector) + CSV, under
    /bluetooth/captures. AdvA + AdvData are real; access-address/PDU-header/CRC
    are reconstructed (the controller strips them) and labeled.
  - **2.4 GHz > Receivers > Jammer detector** — nRF24 RPD energy heuristic for
    broadband or carrier jamming (energy-only likelihood, not proof).
- Both capture apps reuse the proven promiscuous / passive-scan engines, so
  radio handoff stays on the tested start/stop path.
- **Next:** replug the board, then flash + verify all three on COM11.

## Latest (2026-12-12, Claude) — flash headroom + nRF24 packet feed + polish
- **Flash space solved.** Custom `partitions.csv` uses the full 16 MB flash
  (12 MB app). Firmware dropped from 94% to ~25% — lots of room for the
  transmission work next. Boots with saved settings intact (nvs kept at 0x9000).
- **nRF24 Packet feed** captures real ShockBurst/ESB packets (receive-only),
  groups duplicates, shows per-packet details + vendor hint, filters by address,
  and saves CSV + Wireshark PCAP to `/nrf24/captures`.
- **Attacks icon** redrawn (clean WiFi fan + bolt); save toast uses the SD-X icon.
- **Hardware limit to know:** an nRF24 can only decode 2.4 GHz GFSK ShockBurst.
  WiFi (OFDM) and BLE link-layer packets come from the ESP32-S3's own radios —
  those live in the WiFi → Sniffers and Bluetooth → Sniffers apps, not here.
- Unpushed: local commits are ahead of GitHub (push when you want).

## ⚠️ In-progress / unstable
- Before further charging verify cell maximum voltage, charger specification and cell voltage by meter. GPIO39 reports input presence only.
- Physical panel quality at 60 MHz and encoder/BOOT feel still need an
  on-device check. Serial screenshots come from the framebuffer.
- **UI pass 3 (2026-12-10): screen savers, SD formatter, notification
  banner.** Verified by device screenshots. **"Format card" was NOT run on
  hardware by Claude**; the user has since formatted their card on the
  device and the folder tree is there (verified in Files).
- A physical SD removal and reinsertion is still pending. The polling
  transitions passed a native C++ test with a simulated card.

## Low-power timeout (2026-12-12)
- Display → Sleep timeout turns off the backlight, puts the panel to
  sleep, clears the NeoPixel, and enters ESP32-S3 light sleep. The
  current UI stays in memory. Live diagnostic views still stay awake.
- Encoder movement, an encoder press, and BOOT wake the UI. An input
  used to wake the display is consumed.
- With the SD detect pin unwired, a timer briefly wakes the CPU for
  the next card check (about every 1.5 seconds). A reported card
  insertion or removal restores the display and shows the notification.
  Timeout timing still starts when the saver begins, or at last
  activity when the saver is disabled.
- Peripheral boards share a powered rail. Total battery current
  savings depend on the hardware and need an external meter.
- Flashed on COM11 and verified light-sleep entry and a resumed UI in
  a USB serial test. Physical wake controls and SD hotplug still need
  on-device handling checks.
  [ESP32-S3 sleep modes](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32s3/api-reference/system/sleep_modes.html)

## Battery power (2026-12-12)
- Status battery and percentage fade from gray at 80% through yellow at 45%, orange at 25% and red at 10%. The green bolt means charger USB is present regardless of SOC trend.
- Settings → Battery shows cell voltage, percentage, and gauge-estimated
  SOC trend. The top bar uses the same reading. The MAX17048 register
  driver polls every two seconds and retries when the gauge is absent.
- GPIO39 now senses the divider active-high with pull-down. COM11 flash verified. Plugged in read 4.238 V at 96%. Physical unplug showed Charger USB removed, 4.170 V and no bolt despite a lingering +11.2%/h. Mock tests passed both edges and boot states.
- Wired I2C uses GPIO8 for SDA and GPIO18 for SCL. See
  [power setup](docs/power-setup.md) for the gauge and power-path plan.
- The blue charger is provisionally TP-series. Confirm the marking,
  the pad labels, the protected cell specifications and the TPS63802
  output voltage before connecting the charging and power stages.

## WiFi module (first real feature, 2026-12-10)
- WiFi diagnostics use standard network discovery and receive-only
  monitoring. The Attacks menu contains interface stubs.
- `src/wifi_scan.cpp` engine: radio off unless a WiFi screen is open.
  Full discovery uses channel zero for all channels in the ESP32-S3
  driver's configured country range. The passive monitor hops over the
  same range and the graph and waterfall use its endpoints.
  Single-BSSID quick scans drive the monitor; CSV saves to /wifi/scans/.
- `src/app_wifi.cpp` screens (AppSpec, see "Apps" below):
  - **Scan networks**: list (signal bars, dBm, channel, security), Scan
    again, Save to SD → details (BSSID, channel, signal, quality,
    security) → **Signal monitor** (live dBm, quality bar, graph; keeps
    the screen awake).
  - **Channels** opens on the graph and refreshes the AP scan every
    four seconds. Press the knob to switch between graph and waterfall.
    Hold the knob for a channel comparison with dwell-normalized frames
    per second, same-channel and overlapping AP counts, and the three
    strongest nearby APs on the detail page. The observation window is
    60 seconds and fills while the passive waterfall or comparison
    runs. Hold the knob again in comparison to save a snapshot.
  - Hold the knob in a named SSID's details to pin it. Detected pinned
    networks sort first and keep up to 16 full-scan RSSI readings in
    RAM. Pin names persist in NVS. Hold BOOT to rescan while in details.
  - Split into two sections (like Marauder / ESP32-DIV / SB v1-v2):
    - **Sniffers**: Scan networks and Channels, plus the ten receive-only
      views committed in `f87f588`. See `.ai/WIP.md` for the screen list.
    - **Attacks**: `ItemKind::AttackStub` — menu + a red "Interface only -
      does not transmit anything" screen. NO transmit code exists (beacon
      spam, rickroll, deauth flood, probe flood, evil twin, evil portal,
      karma, channel switch). UI mockups only, per AGENTS.md scope.
  - Both display layouts use large WiFi cards with icons drawn directly
    on the card. Attacks uses a bolt through split WiFi arcs.
  - Sniffers and Attacks submenus use V2-style row numbers. Network
    discovery, Beacons and Vendor Summary use a flash-resident IEEE MAC
    registry, with Vendor fields on the access point details screens.
- Verified on the device: 7-10 networks found, monitor tracks live RSSI.
- Scan Networks and Beacons group exact matching SSIDs into one row and
  show observed 2.4 GHz channels. Hidden APs get separate rows. Scan
  details and live signal use the group's strongest AP. The CSV and
  channel analyzer operate on the individual AP records.
- Packet Monitor uses the V2 WiFi waterfall's continuous thermal palette,
  overlapping peaks, gain and bilinear history sampling. It holds each
  channel's latest observed activity and writes to a 128-row history in
  PSRAM. The rate trace and frame mix are on the same screen.
- Security Overview summarizes advertised access-point security. Its bars
  are shares of detected APs. Unknown, Enterprise, OWE and WPA2/WPA3
  transition have distinct rows.

## Input & performance (2026-12-10)
- Long-press: Button::poll() (src/main.cpp) distinguishes short (on release)
  from long (>=550 ms). Apps get it via AppSpec.hold(int which): 0 = knob
  held, 1 = BOOT held.
- Scan networks: list is networks only; knob-hold = Save CSV, BOOT-hold =
  rescan (no action rows). Scan + all sniffer lists keep the screen awake.
- Display SPI raised to 60 MHz (gfx->begin) for faster flush / scrolling.
  If the panel shows noise, lower it in src/main.cpp.
- Scan and beacon selection redraws now repaint two rows when the viewport
  stays in place. Measured render and flush on COM11 before and after:
  Modern List scan 52.3 → 17.6 ms, Modern Compact scan 46.2 → 17.6 ms,
  and Modern Compact Beacons 46.0 → 17.7 ms (median).
- Screen-off delay starts at saver activation or, with the saver off,
  at the last activity. Live screens that keep the display awake retain
  that behavior.
- After the visual refresh, the Compact scan median was 15.7 ms. Serial
  verification confirmed a live waterfall, both dark layouts, Compact
  in light mode and matching skull pixels at the animation/boot boundary.

## Apps (feature screens)
- `ItemKind::App` + `AppSpec` (include/ui.h): enter/exit/draw/tick/move/
  select/back/keepAwake. Apps draw with `include/ui_kit.h` (header, footer,
  rows incl. signal bars, lists, info tables, message) so they match both
  layouts automatically. Register in include/apps.h, link in menus.cpp.

## Bluetooth (BLE)

- Bluetooth opens the same full-width Sniffers and Attacks cards as WiFi,
  with numbered submenus. V2 commit `d537fe3` lists seven entries per
  submenu in `src/ui/MainMenu.cpp`. The seven V3 attack previews use
  `ItemKind::AttackStub` with no radio callbacks.
- BLE Radar shows up to twelve recent advertisers with Near, Medium and
  Far bands. The selected device shows vendor, time last heard and a
  24-second RSSI trace with gaps for missing samples. Stale dots fade
  and expire after 20 seconds. Details include the estimated distance.
  The ESP32-S3's single antenna supplies RSSI. Dot angles only provide
  layout spacing and the estimate uses a nominal -59 dBm at one metre.
- Press the knob in BLE Analyzer to switch between the summary and
  the WiFi-style thermal waterfall. The BLE waterfall plots report
  density by RSSI across nominally 32 seconds of 250 ms samples.
  Press again or use BOOT to return to the summary.
- Company ID Filter searches all embedded Bluetooth SIG entries by name
  or hex ID. Hold the knob on a vendor to toggle its favorite. Favorites
  are stored in NVS. Advertisement filters add a minimum RSSI,
  connectable status and a 16-bit service UUID. Active filters apply to
  both the all-matches view and selected-company results.
- Nearby Advertisers, Advertisement Monitor, Advertised Services and
  Vendor Summary still share the receive-only survey.
- The common ESP32-S3 NimBLE passive discovery session keeps up to 64
  current addresses in RAM. Press BOOT to exit, or hold the knob to clear
  observations. App screens keep the display awake.
- Verified on COM11: all seven tools received live advertisements and
  stopped on exit. Opening a Bluetooth attack preview left scanning off.
- Latest serial check covered Radar and device details, the BLE summary
  and RSSI waterfall, Company ID search and favorite persistence, and
  the existing WiFi Channel waterfall. It also covered the Files rename
  editor, marking two items and canceling the deletion confirmation.
  Rename/delete mutations ran on a native simulated FAT filesystem.
- Final diagnostics verification covered live channel comparison and
  waterfall, SSID pinning and scan trend, BLE radar and filter controls,
  plus WiFi and BLE snapshot saves and reopens on the device. A pair of
  BLE snapshots compared successfully in Files.

## UI
- WiFi, Bluetooth, Files (SD browser) and Settings work. Files now
  supports a knob-controlled editor, paging, rename with numbered
  collision handling or explicit file replacement, and confirmed
  deletion for single items or marked items on the current page.
  Hold the knob on a row to start selection and check that item. Both
  file and folder rows show checkboxes. Press to toggle a row, double
  press for the inline Delete, Rename, and Select all/Clear all controls,
  or hold to exit. Rename is available with one item checked. BOOT
  cancels editing or confirmation. The new controls and icons were
  verified on COM11 with existing files left intact.
  Files opens versioned `.sb3` radio snapshots and compares two checked
  snapshots of the same radio in the same folder. WiFi saves in
  `/wifi/scans`. Hold BOOT in BLE Analyzer, Radar or Nearby Advertisers
  to save in `/bluetooth/scans`. Snapshots store aggregate metrics.
  Replacing a file stages the destination under an SB3 rename backup
  name until success and attempts to restore it on error. A backup
  that could not be restored stays on the card for recovery.
- 2.4 GHz and Tools are `Placeholder` items.
- Screenshots: `docs/ui/` (captured from the real board).
- Controls: turn = move, knob press = select, **BOOT (GPIO0) = back**.
- Interface lettering uses the boot title's Oxanium face, and technical
  values use JetBrains Mono. The V3 wordmark is traced from `assets/v3_wordmark_reference.webp`.
  Font licenses are in `assets/fonts/`.
- Layouts (Settings → Display → Layout):
  - **Modern List**: up to six two-line rows.
  - **Modern Compact**: a two-column home grid and up to nine two-line rows.
    Both layouts share insets, typography, dividers and outlined selection.
    The former Classic V2 selection migrates to Modern Compact.
- Themes: Toxic Yellow, Toxic Green, Cosmic Purple, Arctic Blue, Crimson
  Red, **Ghost White** (monochrome, = V2's look). **Mode: Dark / Light.**
  In light mode bright accents are darkened for text (`accentInk()`).
- Settings groups (V2-style): **Display** (brightness, theme, mode,
  layout, sleep timeout, boot animation on/off, invert colors, rotate
  180), **LED** (on/off, color = theme or fixed, brightness, effect
  solid/breathe/flash-on-input), **Storage** (card info, browse files,
  remount), **Battery** (MAX17048 telemetry), **System** (about,
  restart, restore defaults — both confirm first).
- All settings persist in NVS (`src/settings.cpp`, table of fields).
- The top bar shows the skull and microSD on the left, with the battery
  on the right. The SD outline and lettering follow the supplied
  reference, with a mirrored notch and three evenly spaced contacts.
  Both top-bar SD states now use 20-pixel-tall masks.
  Mounted is white in dark
  mode and high contrast in light mode. Empty is dim. Removal uses the
  card with an X in red and a brief SD removed notice.
- The boot warning uses a clean exclamation triangle. The remount,
  Restore defaults and Rotate 180 arrows use tangent-aligned tips.
- Bluetooth's rune has radio brackets that appear in its hover animation.
  The Attacks card uses a bolt with interrupted WiFi arcs.
- **Screen savers** (`src/saver.cpp`, Display → Screen saver / Saver
  starts / Preview saver): Off, Skull, Matrix, Starfield, Radar,
  Hyperspace (lightspeed streaks, speed changes randomly; no centre flash), Pixel Drift, Bounce, Retro
  Grid. All incremental (erase what was drawn, draw new) so only changed
  8x16 cells are sent: measured 40-62 fps (Skull/Matrix/Bounce/Drift ~60,
  Grid ~44, Radar/Starfield/Hyperspace ~41). The panel bus is 40 MHz, so
  a full-screen frame alone would be ~16 fps. `tools/saverfps.py` prints
  per-style fps from the firmware. Default Skull after 15 s. Any input exits (swallowed). "Screen
  off" (backlight) is separate and now offers 15 sec; old stored values
  are migrated (NVS key `timeout` → `tmo`).
- Hardware messages use a centered pill at x=160 for 2.2 s, with 260 ms eased fades. The battery and percent stay fixed. Battery ends 14 px from the right edge in both states. The bolt fades in before the percentage. COM11 upload verified, USB undetected at 99%. Checked 0–100% with the longest notice, at least 10 px clearance.
- USB and SD notices use the status bar. App feedback uses the footer for 2.6 s. Notifications restart idle timing. Battery shows three-decimal cell voltage, session low/high since boot or gauge recovery, trend, USB and time to light sleep. A five-second warning appears in the bar or over the saver. COM11 upload verified. Serial J previews USB status. Captured USB connected with all icons visible at 97% and 4.196 V. Host timer tests passed. Matrix saver counted from 5 to 1 and COM11 confirmed light sleep.
- **Storage → Set up folders / Format card**: Format = confirm → FatFS
  `f_mkfs` FAT32 32 KB clusters (falls back to any FAT for tiny cards) →
  remount → folders. Folder tree: /wifi/{scans,captures,lists},
  /bluetooth/{scans,captures}, /nrf24/{scans,captures}, /tools, /logs,
  /system/{config,themes} + README.txt (`STORAGE_FOLDERS` in storage.cpp).
- Serial debug extras: `v` preview saver, `1`-`8` preview a style, `h` home,
  `T` log render and flush times for the next 20 UI frames.
- Renderer flush now sends each changed 8x16 cell run separately (was one
  full-width strip per 16 rows); build uses -O2.
- Hover animations on main-menu icons (wifi reveal, bluetooth trace,
  radio waves, wrench rock, gear spin). ~32 ms per animated frame.
- Boot: the skull is centered throughout the splash (~4.3 s). The title and
  V3 wordmark fade in as the radio bars settle, then boot runs real steps
  with spinners: NVS, PSRAM 256 KB test, display, framebuffer, SD mount,
  controls stuck-check, LED, WiFi init (then off), BT controller (then
  off), NRF24 x3 write/readback probe, MAX17048 version and cell reading. Results OK /
  FAIL (red) / NC (amber, "not connected"). Log scrolls (5 rows). A FAIL
  never blocks boot: it holds 2.5 s then continues.
- SD hotplug: `storagePoll()` checks the card every 1.5 s. It reads
  sector zero while mounted and probes over SPI with CMD0 while unmounted,
  since the DET line is unwired. Healthy cards mount automatically in
  either case, from an empty boot or after removal. A detected card with a
  failed mount waits 30 s before retrying while continuously present.
  Mount changes refresh Files and show a toast. Manual remount is still
  available under Settings → Storage. On COM11, the card recovered from
  a detected disconnect during BLE testing and Files loaded the root
  directories without using the manual Remount action.
- Display: `ips=false` in main.cpp. Runtime fixes in Settings → Display:
  Invert colors / Rotate 180.

### Code map (UI)
- `src/menus.cpp` — menu content. Edit this to add/rename entries.
- `src/ui.cpp` / `include/ui.h` — screens, both layouts, input handling.
- `src/render.cpp` / `include/render.h` — PSRAM framebuffer, anti-aliased
  shapes/text, `flush()` pushes only changed pixels (16-row bands).
- `src/splash.cpp` — splash + boot screen log (bootStep/bootStepDone).
- `src/storage.cpp` — SD mount (cached size/used), listing, unplug check.
- `src/settings.cpp` — settings fields, themes, accent/ink colors.
- `tools/gen_assets.py` → `include/gen/assets.h` + `src/gen/assets.cpp`
  (logo, V3 wordmark, icons, hover frames and fonts). Re-run after
  changing assets. Never hand-edit gen/.
- `tools/devscreen.py COM11 shot|keys|anim` — screenshots, remote key
  presses, splash capture over serial (firmware debug commands n/p/e/b/s/a/r/B).
- PSRAM enabled in platformio.ini (`qio_opi` + `BOARD_HAS_PSRAM`).

## Current state of the firmware (`src/main.cpp`), all verified on hardware
- **Display**: ST7796 320x480 via Arduino_GFX `Arduino_HWSPI` (shared bus
  class, `is_shared_interface=true`). User confirmed text renders on the
  physical panel.
- **Backlight**: PWM on `PIN_TFT_BL` (LEDC, 5 kHz, 8-bit). Set from
  Settings → Brightness (min 8/255), saved in NVS.
- **Rotary encoder**: ESP32Encoder half-quad, 2 counts per detent = one
  UI step. Knob press = select. Serial logs `knob: count ... -> N step(s)`.
- **BOOT button (GPIO0)**: UI back. Serial logs `BOOT: back`.
- **Onboard NeoPixel** (GPIO48): shows the active theme color at the
  backlight brightness.
- **microSD**: mounted during the boot screen with the Arduino `SD` library
  (CS = GPIO9, 4 MHz, 1 MHz fallback); result shown as a boot line and in
  About. The old write/read self-test no longer runs at boot. If mount
  fails, a raw CMD0 probe decides "card not FAT32" (0x01) vs
  "no card / wiring" (0xFF).
- **PSRAM**: 8 MB octal, holds the UI framebuffers. Splash runs ~23 fps live.
- **Settings persistence verified across a hard reset** (2026-12-10:
  set Purple + Classic, reset, both came back; restored to defaults).

## SD wiring — use the board's OWN labels (Adafruit 4682)
| Board pad | ESP32-S3 |
|---|---|
| 3V | 3.3V |
| GND | GND |
| CLK | GPIO12 |
| SI (also CMD) | GPIO11 |
| SO (also D0) | GPIO13 |
| CS (also D3) | GPIO9 |
| D1, DAT2, DET | not connected |

**Lesson learned:** earlier instructions said "DI/DO", which this board
doesn't print. The user's MOSI wire ended up on the D1 pad (SDIO-only),
so the card never heard any command. Always give wiring in the exact
silkscreen labels of the specific board.

## Confirmed hardware (from user's AliExpress order history)
- ESP32-S3-N16R8 dev board (has an onboard NeoPixel on GPIO48)
- 3.5" SPI TFT, ST7789V/ST7796S driver family, 320x480
- MAX17048 battery fuel-gauge module (I2C/STEMMA QT)
- 3x EByte E01-2G4M27D (NRF24L01+ PA/LNA, SPI)
- Adafruit 4682 microSD breakout (SPI)
- 2x TPS63802 buck-boost modules (power only)
- Rotary encoder: EC11-style, exact model unconfirmed

## Decision log
- **Mac working copy: `~/ProjectSkullBreakerV3`** (2026-12-10). Clone of
  the GitHub repo; other machines stay in sync via `git pull` / `git push`.
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  `docs/PRIOR_VERSIONS.md` is reference only.
- TFT and SD on SPI2 (SCK 12, MOSI 11, MISO 13). All three NRF24s on SPI3 (SCK 40, MOSI 41, MISO 42).
- **SD CS moved GPIO48 → GPIO9** (2026-12-10) because GPIO48 is the
  onboard NeoPixel. I2C SCL moved GPIO9 → GPIO18 to free it (I2C not
  wired yet). `include/pins.h` is authoritative.

## NRF24 receivers
Spectrum / Noise / Channel activity / Activity analyzer are real RPD energy
views. **Packet feed now captures REAL Enhanced ShockBurst (ESB) packets**
(not the old V2/SBT2 placeholder): nRF24 pseudo-promiscuous mode, 2-byte sync,
hardware CRC off, every candidate validated by a software CRC-16 so only
genuine over-the-air frames appear (Bastille nrf-research-firmware method, see
`include/esb_decode.h`). Rows show the real 5-byte address, channel, data rate
and payload length; press for details (PID, receiver set, payload hex, copies).
Same frames group into one row (OR-ing the receiver mask into a copy count).
Each sweep alternates 2M and 1M. Receive-only: no TX/inject/jam path.
Decode verified by a host port test (valid accepted; corrupted/noise rejected
at ~0.005%). COM11 flashed, all 3 RX detected, honest "Listening / 0 packets"
empty state confirmed. **Hardware ceiling:** an nRF24 only demodulates GFSK
ShockBurst (1/2/250k) — it cannot capture WiFi (OFDM) or BLE link-layer, so
"every 2.4 GHz packet" means every ESB packet from any device. SD CSV import
schema: `time_ms,address,channel,rate,pid,length,receiver,payload`.
**Still to verify/build:** live capture of a real ESB device (needs a wireless
mouse/keyboard dongle near the board); vendor/address filtering; on-device SD
save (CSV + Wireshark PCAP).

## Next step (concrete)
1. Confirm the charger marking and cell specifications. Check the
   regulator by meter and identify the USB input pads
   before testing charger operation under load.
2. With Files open, remove and reinsert an idle microSD card and check the
   removal and mounted toasts and the restored directory list. User
   hand-tests the knob, BOOT, and panel quality at the current 60 MHz.
   If off, read the serial `knob:` lines and adjust `ENC_COUNTS_PER_STEP`
   / `ENC_DIRECTION` in `src/main.cpp`.
3. Verify live ESB packet capture: bring a 2.4 GHz wireless mouse/keyboard
   (or other ShockBurst device) near the board and open Packet feed. See
   docs/nrf24-wiring.md. Then finish vendor filtering and SD save (CSV + PCAP).
4. Confirm the exact rotary encoder model.

## Open questions / needs a human decision
- User said "the screen is inverted" (2026-12-10). ips was flipped to
  false; unconfirmed whether that fixed it or they meant upside down.
  Both are now toggles in Settings → Display.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. Do not assume you
know the plan from a chat transcript you can't see.
