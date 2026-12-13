# WIP handoff log (live — another AI can resume from here)

## 2026-12-12 — Real ESB packet capture (Claude) — replaces V2/SBT2 feed
User: "make it real packets nothing fake ... every 2.4 GHz packet not some
special packet ... group same ones, click for details, filter by vendor,
save to SD in a Wireshark format."

Done so far (committed as milestone 1):
- `rx24` engine (`include/radio_checks.h`, `src/radio_checks.cpp`): added
  pseudo-promiscuous ESB capture alongside the energy detector.
  `startSniffer()` sets 2-byte sync (0x00AA), SETUP_AW=0, EN_AA off, pipe 0,
  RX_PW=32, CONFIG=0x03 (hardware CRC OFF). `pollSniffer(handler)` is
  non-blocking: tune → 6 ms dwell → drain FIFO → hop; each full sweep
  alternates 2M and 1M. Register readback validates its own config (CONFIG
  0x03, not RX_ON) so the energy-mode readback check doesn't reject it.
- `include/esb_decode.h` (shared, pure, host-testable): `decodeFrame()` ports
  Bastille nrf-research-firmware src/radio.c — two-pass 1-bit-shift
  reconstruction + CRC-16-CCITT (poly 0x1021, init 0xFFFF) over address(5) +
  9-bit PCF + payload. Only CRC-valid frames returned → noise rejected.
- `src/app_rf24.cpp` packetFeed: real `Packet` (addr[5], channel, rate, pid,
  length, data[23], copies, mask). `onFrame()` fed by pollSniffer. Dedup/group
  on addr+channel+rate+pid+len+payload within 1 s, OR-ing the receiver mask
  (= "copies"). Row shows address / CH / rate / bytes; details show address,
  channel, data rate, length, PID, receiver set, payload hex, copies. Empty
  state is honest "Listening / 0 packets". No SBT2/V2 strings anywhere.
- CSV schema is real: `time_ms,address,channel,rate,pid,length,receiver,payload`
  (parser rewritten, hex fields). docs/packets.csv header-only. menus.cpp
  subtitle now "Captured ESB packets".
- HOST TEST (scratchpad/esb_test.py, Python port of esb_decode.h): valid
  frame accepted + fields recovered; corrupted payload/address rejected;
  all-0/all-FF rejected; shifted buffer not misdecoded; zero-length ok; random
  noise validates at 1/20000 (~0.005%, = the ~1/65536 a 16-bit CRC allows).
- Build 94.0% flash / 42.6% RAM. Flashed COM11. All 3 NRF24 now DETECTED
  (user wired #2/#3). Packet feed enters "3 receivers, promiscuous capture"
  and shows the honest "Listening / 0 packets" state. No ESB device was
  transmitting, so 0 is correct.

HARDWARE CEILING (tell the user, don't overpromise): an nRF24L01+ can only
demodulate GFSK ShockBurst/ESB (1/2/250k Mbps). It CANNOT capture WiFi (OFDM)
or decode BLE link-layer. "Every 2.4 GHz packet" here = every ESB packet from
any device (mice, keyboards, drones, RF24 gadgets), which is what this does.
WiFi/BLE nearby are correctly rejected by the CRC.

Milestone 2 (committed): DONE except live-device check.
- Battery top bar: digits were ~1.5 px high of the icon; `battery()` in
  src/ui.cpp now draws the label at `cy - lineHeight/2 + 2`. Verified on COM11
  (text center 15.5 vs icon 15.0; bottoms aligned at y=20).
- FILTER: knob-hold on a packet filters to that 5-byte device address (hold
  again, or BOOT, clears). Header shows the filter + best-effort vendor (OUI
  lookup via mac_vendor; labeled a hint since ESB addresses aren't guaranteed
  OUIs). `visibleCount/visibleOffset/matches` map display rows to feed offsets.
- VENDOR in detail: details now have a Vendor row + vendor in the list sub.
- SAVE: BOOT-hold writes the shown packets (respects the filter) to
  /nrf24/captures/capture_NNNN.csv AND .pcap. PCAP = libpcap, DLT_USER0 (147),
  each record = 8-byte pseudo-header [chan,rate,pid,addr0..4] + payload; opens
  in Wireshark (add a User DLT dissector to decode). Verified the save control
  on COM11 (empty feed -> "Nothing to save" toast). Controls doc updated in
  docs/nrf24-wiring.md.
- Build 94.1% flash / 42.6% RAM.

STILL TODO:
- LIVE capture + populated save/import need a real ESB device (wireless
  mouse/keyboard dongle) near the board — user-only (no TX on our side).
  Watch Packet feed fill, group, open details, filter by the device, BOOT-hold
  to save, then open capture_0001.pcap in Wireshark / capture_0001.csv.
- Optional next: a dedicated VENDOR PICKER filter (scroll/search manufacturers
  like the BLE Company-ID filter via knob_text) rather than address-focus only.

## 2026-12-12 — All-channel packet feed
Receivers #4 Packet feed merges V2 SBT2 frames across channels 0–125. Hold knob for separate /nrf24/captures/packets.csv view. #5 Activity analyzer retains energy history. COM11 flashed, all three RX detected. Verified listening, clear, missing SD file and return to energy view. Host simulations passed all channel/receiver combinations, duplicate grouping, 128-entry wrap, sample CSV details and invalid input. Live V2 source and populated SD import still need hardware verification.

## 2026-12-12 — Live frequency activity
Replaced test-only packet view with 2.4 GHz Activity analyzer. All 126 channels rotate across available receivers. Group by MHz, press for graph and hit statistics, turn to browse, hold knob to clear. COM11 boot detected three NRF24s. Verified 83 frequencies, details and clear/repopulation on hardware. Host tests covered all receiver combinations, burst boundaries and timer rollover. Gaps of 100 ms start new bursts. These are energy hits only.

## 2026-12-12 — USB indicator and packet list
COM11 flashed. All three NRF24s passed boot. Verified five UI-only attack previews, analyzer empty state, tuning and clearing. Newest 128 V2 SBT2 test packets grouped by duplicate receptions, with sender radio number, mode and packet details. No unique device address in this format. Host tests passed duplicate merging, detail formatting, ring wrap and USB fades with zero trend. Live V2 frames and connected USB indicator remain unverified on this build.

## 2026-12-12 — Waterfall and packet groups
Replaced ESB receiver screen with a channel-grouped Packet analyzer for V2 SBT2 frames. Spectrum and Noise use the shared WiFi/BLE waterfall, V2 color scaling and visual decay. COM11 upload verified, three NRF24s detected, live waterfall and analyzer navigation tested. Host tests passed 126 groups, duplicate handling, reset and waterfall wrap. Live SBT2 frames still needed for hardware verification.

## 2026-12-12 — Passive 2.4 GHz receivers
All three NRF24s passed SPI3 on COM11. Flashed 2.4 GHz Receivers (spectrum, expanded waterfall, noise, channel groups, V2 SBT2 counters) and ten inert Attacks previews. Verified all views and energy hits on hardware. Mock tests passed all eight module combinations, channel coverage, SBT2 filtering and shutdown. Next check reception with a known V2 diagnostic source. Energy bins do not identify devices or protocols.

## 2026-12-12 — Radio diagnostics
Settings → Radios checks SPI3 on entry. Press to retest all five. COM11 boot, screen and knob recheck verified WiFi and BLE idle, NRF24 #1 online, #2 and #3 offline (FF/FF at 4 MHz and 1 MHz). Mock tests passed for slow retry, missing device, bus failure, restoration and recovery. Power off and check supply, ground, CSN 7/16 and the shared SPI3 branches to #2 and #3. Recheck after power-up.

## 2026-12-12 — Dedicated SPI3

TFT and SD on SPI2 (SCK 12, MOSI 11, MISO 13). All three NRF24s on SPI3 (SCK 40, MOSI 41, MISO 42). COM11 flashed. SPI3 initialized successfully, display and SD passed. All three radios reported NC. Power off, wire radio 1 per docs/nrf24-wiring.md and verify detection before adding the others. Prior WiFi callback error did not recur in this boot.

## 2026-12-12 — Shared SPI startup
Prepared all radio CE low and CSN high before display and SD startup. COM11 upload verified. Display and SD OK, NRF24 #1–3 NC. Wire radio 1 per docs/nrf24-wiring.md with all power off, then check boot before adding others. Separate WiFi netstack callback error 12308 logged during boot despite MAC check passing.

## 2026-12-12 — Battery alignment
Battery ends 14 px from the right edge in both states. The bolt fades in before the percentage. COM11 upload verified, USB undetected at 99%. Checked 0–100% with the longest notice, at least 10 px clearance.

## 2026-12-12 — Status bar motion
Hardware messages use a centered pill at x=160 for 2.2 s, with 260 ms eased fades. The battery and percent stay fixed. The 15 px lightning slot fades together with the green tint. Verified COM11 upload and USB connected preview at 98%. Host tests passed both fades and measured all labels against 100% plus the bolt.

## 2026-12-12 — Power UI
USB and SD notices share the gap between status icons for 2 s. App feedback uses the footer for 2.6 s. Notifications restart idle timing. Battery shows three-decimal cell voltage, session low/high since boot or gauge recovery, trend, USB and time to light sleep. A five-second warning appears in the bar or over the saver. COM11 upload verified. Serial J previews USB status. Captured USB connected with all icons visible at 97% and 4.196 V. Host timer tests passed. Matrix saver counted from 5 to 1 and COM11 confirmed light sleep.

## 2026-12-12 — Charger divider
GPIO39 now senses the divider active-high with pull-down. COM11 flash verified. Plugged in read 4.238 V at 96%. Physical unplug showed Charger USB removed, 4.170 V and no bolt despite a lingering +11.2%/h. Mock tests passed both edges and boot states. Before further charging verify cell maximum voltage, charger specification and cell voltage by meter. GPIO39 reports input presence only.

## 2026-12-12 — Battery colors
Status battery and percentage fade from gray at 80% through yellow at 45%, orange at 25% and red at 10%. A positive MAX17048 trend estimates charging and shows green with a bolt. Both palettes passed host checks. COM11 flashed and verified gray at 95%. Live charging remains unverified.

## 2026-12-12 — Battery
Checked register scales, sequenced I2C reads, added optional USB sense and wake notifications, built and flashed via COM11. MAX17048 passed boot on COM11 (version 0x0012, 4148 mV, 96%). Serial F and the Battery screen agree. GPIO39 senses an optional isolated active-low charger USB signal. Mock tests passed for debounce, removal, gauge recovery and signed trend. Physical charger detection awaits verified input pads and an interface.

Keep this current as work proceeds. Newest notes at the top of each section.
This file is the step-by-step record the user asked for so a different AI can
pick up if usage runs out mid-task.

## Current task (2026-12-10)

### BLE sniffers

- Referenced V1's BLE Scanner/Analyzer, V2's advertisement monitor and
  Company ID database, the Marauder advertiser/RSSI display, and DIV's
  report counts and last-seen fields.
- Added three numbered Bluetooth views and a shared passive NimBLE
  observer. The observer queues report metadata, shows recent advertisers,
  and tears down scanning on exit. Bluetooth vendors use 3,982 Company IDs
  from V2's embedded database with the IEEE lookup as the public MAC fallback.
- Host fixtures verified name, Company ID, service metadata, truncated
  advertising data, and the embedded company table.
- Built and flashed to COM11. Live captures confirmed the advertiser list,
  detail fields, rate graph and manufacturer groups. Opened all three BLE
  views, returned to WiFi for a full scan, and reopened BLE successfully.
  The image uses 92.0% of the current app partition.

### Numbered WiFi menus, type and vendor data

- Matched V2's two-digit WiFi menu rows. Replaced repeating Settings
  action icons with distinct glyphs and removed repeated picker icons.
  Regenerated the Oxanium headings and labels with its bundled OFL file.
- Downloaded IEEE MA-L, MA-M, MA-S and IAB, then embedded 59,313
  prefixes and 34,124 distinct display names in 1,181,316 bytes. Ran a
  host fixture against the actual generated data for each prefix width,
  local, group and explicitly random BLE addresses.
- Routed vendor results to Scan Networks, named beacon lists, AP details
  and Vendor Summary. A grouped SSID displays the strongest seen AP's
  registrant. Vendor Summary allows scrolling through all observed groups.
- Built and flashed to COM11. Verified both numbered menus, the vendor
  on live Scan Networks and Beacons rows and details, Vendor Summary
  navigation, and the refreshed Display menu.

### Attacks icon refinement

- Replaced the reticle with a fractured WiFi signal, using the skull's
  angular crack as the cut across the signal arcs. Generated the icon in
  all firmware sizes from the same source.
- Built and flashed on COM11. The selected Attacks tile in the framebuffer
  matched the generated icon silhouette.

### Driver channel coverage and display timing

- Kept native all-channel discovery and made the receiver and plot axes use
  the same driver-reported country channel range. The log reports a
  complete passive sweep only after every channel tunes successfully.
- Removed the colored backgrounds behind WiFi card icons and changed
  Attacks to a reticle.
- The screen-off timer now uses the saver start timestamp. With the saver
  off, it continues to use the last input timestamp.
- Range and wrap fixtures passed for 1–11, 1–13, 1–14 and shorter ranges.
  The current ESP32 returned 1–11, and the passive engine logged a
  successful tune on all 11 configured channels.
- Timed a 15-second screen-off setting on COM11. The saver appeared
  15.0 seconds after the last input and the display turned off 15.0
  seconds later. With the saver disabled, it turned off 15.0 seconds
  after the last input. Restored the prior device settings.
- Added a second completion check after an initial Arduino scan status
  reported failure. The driver reads its completion and busy flags
  separately, and a completion can land between those reads.
- Rebuilt and flashed the follow-up on COM11. Four consecutive scans
  completed on their first pass, and the waterfall again tuned channels
  1–11.

### Channels toggle and WiFi menu

- Channels opens on its existing access-point graph. Short-pressing the
  knob switches to a larger version of the shared V2 waterfall; pressing
  again resumes scanning for the graph. The scan and receive-only engines
  hand off the radio and BOOT exits whichever mode is active.
- Both UI layouts show full-width Sniffers and Attacks cards on the WiFi
  menu. Sniffers has a radio icon; Attacks has a shield-and-bolt icon and
  opens the existing interface previews.
- Built and flashed on COM11. Serial navigation verified both WiFi
  layouts, an Attacks preview, live history in Channels, rapid switching
  during a scan, resumed graph scans, and the Packet Monitor waterfall.

### V2 waterfall, storage icon and security overview

- Confirmed that GitHub V2 HEAD and the local V2 commit match at `d537fe3`.
  Compared the waterfall in V2's `src/ui/MainMenu.cpp` with its source data
  in `src/wifi/WifiTools.cpp`.
- Replaced V3's channel tiles with the V2 continuous palette, overlapping
  channel peaks, adaptive gain and bilinear sampling of a 128-row history.
  Packet Monitor samples at 50 ms intervals and at hop boundaries. It
  retains each channel's measurement until the receiver revisits it.
- The SD icon shares one filled microSD silhouette across the status bar
  and menu sizes. The two status icons use matching neutral tints when mounted.
- Security Overview scales bars by the total AP count and distinguishes
  Open, Unknown, OWE, Enterprise and WPA2/3 transition. Classification
  fixtures verified these display categories and truncated RSN data.
- Built and flashed to COM11. Serial captures confirmed the live flowing
  waterfall, populated Security Overview and the shared microSD glyph in
  the top bar and Storage menu. Waterfall render and flush took 51.2 ms
  median across 20 frames.

### Visual refinement

- User asked for V2-style charts and the ESP32-DIV visual direction, more
  compact and even spacing, a new font treatment, removal of Classic V2,
  and a centered animated-to-stationary boot transition.
- Reviewed V2's local `src/ui/MainMenu.cpp` waterfall and channel graphs,
  and the ESP32-DIV Packet Monitor and navigation documentation.
- Packet Monitor logs one heatmap row per 13-channel sweep. Its fixed thermal
  scale shows packet counts, with the newest row at the top. The rate trace
  and packet-type breakdown remain on the same screen.
- Modern List now fits six rows and Modern Compact fits nine. They share
  horizontal insets, section dividers, typography and selection colors.
  Old Classic and Compact layout settings migrate to Modern Compact.
- Regenerated the display fonts from the bundled Inter and JetBrains Mono
  sources. Centered the skull for both boot stages and fade the title and
  wordmark in while the last bars settle.
- Built and tested the design through the normal serial navigation path.
  Captured new history across several 13-channel sweeps, both layouts,
  Compact in light mode, and a 108-frame splash plus stationary boot
  screen. Compared the centered skull region pixel for pixel at the
  handoff. Scan selection round trip restores the original framebuffer.
  Compact scan movement measured 15.7 ms median and 15.9 ms maximum.
- After inspection, adjusted the channel legend inset, light-mode
  scrollbar contrast, and the animated grid WiFi icon silhouette.
- Rebuilt and flashed the final revision on COM11. A fresh boot and
  serial smoke test confirmed both layout options and the live waterfall.
  Firmware source is committed as `f2435eb`. Remaining hardware checks
  are physical TFT signal quality and rotary encoder/BOOT feel.

### Codex continuation

- Started from `f87f588` and Claude's unfinished grouping helper in
  `src/app_wifi.cpp`. Wired grouping into the Scan Networks and Beacons lists.
- Groups use exact SSID names. Empty SSIDs stay separate. Each group shows
  its observed 2.4 GHz channels. Scan details and the signal monitor use the
  strongest AP in the group. The CSV and channel analyzer still use per-AP data.
- Tested the shared helper with duplicate channels, stronger representatives,
  distinct case and hidden names, invalid channels, and every channel mask.
- Added Modern Compact under Settings → Display → Layout after SSID grouping.
  It uses V2's home grid and eight-row lists with V3's modern theme and fonts.
- Built and flashed these changes to the ESP32-S3 on COM11. Serial captures
  confirmed the grid, the denser menus, all three scan layouts, scan details
  and signal monitor, and a real grouped beacon with two channels.
- Measured the baseline with serial `T`: scan selection changes were 52.3 ms
  median in Modern List and 46.2 ms in Modern Compact. Modern Compact
  Beacons was 46.0 ms median.
- Changed Scan Networks and Beacons to redraw the previous and new selected
  rows when both are already visible. A changed viewport, live refresh, or
  notification still triggers a full draw. Own the live beacon data for the
  duration of a frame so its partial redraw matches the visible list.
- Rebuilt and flashed the faster scrolling firmware. A one-row move and
  return reproduced the original framebuffer in all three layouts. After
  31 seconds of idling on Scan Networks, a single input still moved the
  selection. Updated medians: Modern List scan 17.6 ms, Modern Compact scan
  17.6 ms, and Modern Compact Beacons 17.7 ms.
- Ran all eight saver previews on hardware. Sampled 30–62.5 fps, with
  Hyperspace at 30 and the other seven at 42.1–62.5. Restored the original
  Modern List setting and brightness after the serial pass.

User, in order, asked for:
1. DONE — Build out ALL passive WiFi sniffers (promiscuous mode). No GPS /
   wardrive (we don't have the hardware). Engine: `src/wifi_sniff.cpp` +
   `include/wifi_sniff.h`. Screens: `src/app_wifi_sniff.cpp` (10 views over
   one engine). Wired in `src/menus.cpp` (WIFI_SNIFF_ITEMS). Wardrive removed.
2. DONE — Copy v2's graph style (bordered rounded cards, line rate-graphs,
   bar charts, trapezoid channel humps, thermal waterfall). Applied in
   app_wifi_sniff.cpp (rateCard, type-breakdown bar, per-channel bars,
   security/vendor bar charts).
3. DONE — SD icon smooth to match firmware (tools/gen_assets.py icon_sd +
   sd_status_mask). Committed 16315fc.
4. DONE — Rework top bar (src/ui.cpp statusBar + battery): defined bar,
   subtle fill + hairline, brand left, SD+battery grouped right. Committed
   16315fc.
5. DONE — Lists (Scan networks + all sniffers) must keep screen awake so the
   screen-off timeout AND screensaver never fire while viewing a list.
   (Sniffer apps already return awake()=true. WIFI_SCAN_APP only keeps awake
   in Monitor view — fix: keep awake in List + Detail too. Also confirm
   main.cpp blocks the SAVER, not just the timeout, when uiKeepAwake().)
6. PARTLY DONE — Scrolling is laggy; make it snappy. Also a general high-FPS /
   fast-response pass across the whole firmware.
   Likely cause: every encoder detent -> full render -> full-screen diff
   flush (~60ms @ 40MHz bus). Fix ideas: coalesce encoder steps per frame,
   don't force a live-tick redraw while the user is actively scrolling,
   avoid rebuilding filtered[] every frame when idle.
7. DONE — In Scan networks, REMOVE the "Scan again" and "Save to SD" list
   rows. Make them actions on the controls instead (we only have 3 inputs:
   rotary=move, encoder press=select, BOOT=back). Plan: add long-press.
   Proposed: long-press encoder = Save to SD, long-press BOOT = Scan again;
   footer shows "HOLD save / rescan". Needs long-press detection in
   main.cpp input + a new AppSpec hook (e.g. void (*hold)(int which)).
8. Implemented by Codex after SSID grouping — New layout OPTION:
   v2's information-dense layout STRUCTURE but with the modern (not the
   "old Watch Dogs") look. Add as a 3rd layout mode alongside Classic/Modern,
   selectable in Settings. settings.mode currently MODE_* ; layout is a
   separate setting (classic() vs modern). Find where layout style is stored.

## Progress since last note (2026-12-10, continued)
- Sniffer auth bug fixed: beacons now show WPA2/WPA3 (parse RSN/WPA IEs in
  the promiscuous callback -> RawPkt.auth -> SniffAp.auth). VERIFIED.
- Long-press added: Button::poll() returns 0/1/2 (none/short-on-release/
  long). main loop routes long -> uiHold(0=knob,1=BOOT). AppSpec gained
  `void (*hold)(int)`. Serial test keys: H=uiHold(0), G=uiHold(1).
- Scan app redesigned: list is networks only; knob-hold saves CSV, BOOT-hold
  rescans; subtitle shows the hint; scanAwake()=true. VERIFIED (toast +
  serial "saved scan_0001.csv").
- All sniffer lists + scan list now keep the screen awake (awake()=true),
  so timeout/saver won't fire while viewing them. (uiKeepAwake resets
  lastInputMs, which blocks BOTH saver and screen-off.)
- FPS: display SPI bumped 40->60 MHz in gfx->begin(60000000) for ~1.5x
  faster full-screen flush. NOTE: screenshots come from the framebuffer, so
  they can't prove the PHYSICAL panel is clean at 60 MHz — the USER must
  confirm no noise/tearing; if bad, drop toward 40000000 in src/main.cpp.
- Encoder detents are already coalesced per loop (one render per frame), so
  scrolling lag was the flush cost; 60 MHz is the main lever without
  rewiring. Loop has no delay() and renders only when dirty.

## Build / flash / test facts
- Build: `pio run`  Upload: `pio run -t upload --upload-port COM11`
- After upload: sleep ~11s, then `devscreen.open_port('COM11')` once to switch
  device to 921600, then use scratchpad cap.py.
- cap.py: `python <scratch>/cap.py "<keys>" <wait_s> <out.png>`; keys sent
  150ms apart, then wait, then screenshot. Keys: h=home, e=select, n/p=nav,
  b=back, 1-8 preview savers, v preview saver.
- Scratchpad: C:/Users/kanaa/AppData/Local/Temp/claude/s/721428027703/scratchpad
- Sniffers menu order (0-based): 0 Scan networks, 1 Channels, 2 Probe
  requests, 3 Beacons, 4 Stations, 5 Deauth, 6 Packet monitor, 7 EAPOL/PMKID,
  8 Pwnagotchi, 9 Hidden SSIDs, 10 Security, 11 Vendor.
- Nav to a sniffer: "h" then "e"(WiFi) "e"(Sniffers) then N*"n" then "e".

## Architecture notes
- AppSpec (include/ui.h): enter/exit/draw/tick/move/select/back/keepAwake.
  Apps draw via include/ui_kit.h (header/footer/list/row/infoTable/message,
  graph primitives via rd::). One app open at a time.
- Sniffer engine is ONE promiscuous session feeding all views; each sniffer
  app enter() calls sniffStart() (which sniffReset()s), exit() sniffStop().
  sniffPoll() must run every loop while open — called from the app tick().
- RAM after sniffers: 31% (ring buffer 256*~56B + tables). Flash 49%.

## Commits this session
- a83c802 (earlier) savers + SD
- 4c28359 WiFi part 1 (scan/channels/monitor)
- b109e19 WiFi Sniffers/Attacks menu split
- 16315fc Top bar rework + smooth SD icon
- (pending) sniffer engine + 10 passive sniffer screens
Author: -c user.email="kanaantheking@gmail.com" -c user.name="arxhsz"
Trailer: Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>

## 2026-12-11 — Bluetooth menu parity and SD hotplug

- Reviewed the seven Bluetooth sniffer and seven attack rows in V2
  (`d537fe3`, `src/ui/MainMenu.cpp`).
- `e1f7aff` reuses the existing SD mount path after the unmounted SPI
  probe sees CMD0 idle. On removal or mount, Files returns to its root
  and reloads. The mount path preserves the existing shared SPI settings
  and uses the Arduino SD driver's default, which leaves formatting off.
- `18271c3` splits Bluetooth into Sniffers and Attacks. The added
  receive-only views share the existing NimBLE survey. Advertised
  Services reports one service field per device. The RSSI screen uses
  five ranges and only counts entries heard within ten seconds.
- PlatformIO built and flashed via COM11. Flash usage is 92.1% and
  static RAM usage is 35.4%. A temporary native C++ test exercised the
  production SPI poll code with an absent, readable and unreadable card.
  It passed boot without media, insertion, removal, reinsertion, failed
  mount backoff and a replacement before the retry deadline.
- Serial navigation on COM11 confirmed live reports and clean exit in all
  seven BLE tools. Attack preview left scanning off. The SD icon indicated
  a disconnect during the tests, then returned to mounted, and Files
  listed the root directory without a manual mount. The cause of the
  disconnect was unobserved.
- Shortened two BLE Sniffers subtitles after checking the 320x480 screen.
- With a real card and Files open, physically remove and insert it to
  complete the electrical hotplug check.

## 2026-12-11 — BLE radar, vendor search and file actions

- Reviewed the existing NimBLE scan, V2-style waterfall renderer,
  Oxanium boot title, UI dispatch and SD file browser.
- Reused one waterfall renderer for BLE and WiFi. BLE collects 250 ms
  rows of advertisement density by RSSI in analyzer mode. Radar uses
  recent smoothed RSSI and a nominal reference for coarse range. Dot
  angles only separate identities because the board lacks bearing input.
- Added the shared knob keyboard to Company ID search and Files rename.
  The Company ID search includes all registry entries. Hold a vendor row
  to toggle favorite. Favorites save to the sb3 NVS namespace.
- Converted both Files entry points to one app. Hold the knob for actions.
  Batch marks are scoped to a shown page. Directory deletion walks the
  tree with a depth limit. File replacement first moves the existing file
  to a unique backup path, and reports if recovery requires that backup.
- Applied the boot Oxanium face to captions and titles. Fixed stale
  file-action state on hotplug and app cleanup on serial Home.
- A temporary native FAT stub exercised invalid names, numeric suffix
  collisions, case-only and long-name renames, replace success and
  rollback, recovery backup retention, recursive deletion and paging.
- COM11 captures showed live BLE reports, radar details, a Bluetooth
  registry query, NVS favorite reload, and a live WiFi Channel waterfall.
  The Files smoke test opened rename, marked two directories and
  canceled at the delete confirmation. Existing card contents were
  left intact. During capture review, split radar circles into four
  arcs to match the renderer and amplified sparse BLE waterfall bins.
- The final PlatformIO build uploaded and verified on COM11. Verified
  visible radar rings, waterfall intensity, and the updated delete
  confirmation via the framebuffer. The temporary test favorite
  survived hardware reset and was then removed. The final image uses
  3,095,174 bytes of flash (92.6%) and 113,840 bytes of static RAM (34.7%).

## 2026-12-11 — Status icons and Files selection

- Rebuilt the Bluetooth and Attacks masks from the existing asset
  generator. Updated Bluetooth hover frames to match its static mask.
  Moved the microSD beside the skull, removed the status bar title
  and increased the mounted icon's contrast.
- Reworked Files around the existing paged directory list. A long press
  starts with the focused item checked. Files and folders both have
  outlined or checked boxes. A second long press exits selection.
- A 320 ms same-row double press restores the initial checkbox state
  and focuses inline actions. Delete still requires confirmation.
  Rename uses the sole checked item even when another row is focused.
  Select all and Clear all operate on the current page.
- Built and flashed the final image on COM11. Framebuffer captures
  verified the new icons and top bar. In Files, verified hold to enter
  and exit, mixed file and folder checks, select/clear all, delete
  confirmation, and the correct rename target when the cursor was on
  an unchecked row. Canceled both operations before writing to the card.
  Flash usage was 92.6%, and static RAM usage was 34.7%.

## 2026-12-11 — microSD, warning and arrow glyphs

- Used the supplied outlined card as the reference for the shared
  microSD masks. Mirrored the side notch, kept SD legible and removed
  the interior line. The X mask serves the removed-card status and
  toast, and the existing format menu uses the same X treatment.
- Redrew the warning exclamation and aligned both circular arrowheads
  with their arc tangents. Generated the device masks and 16-pixel
  mounted and removed previews from the same source.
- Removed the outermost contact nearest the notch and centered the
  three remaining contacts. Verified even spacing in the generated
  pixels and confirmed the updated normal and X masks are present at
  status and menu sizes in the firmware binary.
- Built and flashed the final image on COM11. The framebuffer showed
  the three-contact status icon and Storage menu variant, the X variant
  in Format, and the new warning and rotate icons in Display. Physical
  SD removal was outside this serial check.

## 2026-12-11 — WiFi and BLE diagnostics

- Kept the graph/waterfall press behavior. Channel comparison shares
  its passive receiver with waterfall. The callback counts good RX
  reports by physical channel before queue pressure can drop them.
  A bounded per-visit ring sums observations and listening time over
  the last minute. The front end shows rates per tuned second and a
  20 MHz overlap estimate from recent beacons.
- Added NVS SSID pins, 16-scan histories, and a rescan action in access
  point details. Added BLE callback timestamps and per-address signal
  histories. Radar reads vendor, freshness and proximity in one panel.
- Company ID Filter supports optional RSSI, connectability and 16-bit
  service filters. The receiver deduplicates up to eight 16-bit IDs
  across each advertiser's received service fields.
- Added versioned aggregate .sb3 snapshots, unique paths, temporary
  staging and validated parsing. Files opens a snapshot or compares a
  checked pair from the same radio. The temporary native mock passed
  save/load, per-dwell rate, invalid input and failed-write cleanup.
- Verified the GitHub API reports private visibility and main default.
- Native history checks passed clipping at the 60-second boundary,
  timer wrap, BLE expiration and gaps. The final firmware flashed and
  verified on COM11, using 93.0% of the app partition and 38.3% of
  static RAM. Live checks covered the graph, waterfall, comparison,
  nearby AP details, BLE proximity and filters, and a test SSID pin.
  Saved and compared two BLE snapshots on the SD card, then removed
  the test copies and verified the original empty folder was restored.
- Saved and reopened a WiFi snapshot on the card and verified that
  turning the knob changed the recorded per-channel receive rate.

## 2026-12-12 — Fuel gauge and power setup

- Implemented I2C MAX17048 sampling with version validation, bounded
  retries and state invalidation when a reading is lost. The driver
  reads only, and the charger remains responsible for charge control.
- Mock I2C tests passed polling cadence, conversions, bad chip ID,
  invalid cell voltage, disconnected gauge and recovery.
- The user identified a MAX17048 STEMMA/Qwiic breakout, a TPS63802 module
  advertised in several output variants, and a blue TP-series charger.
  The charger marking, module outputs and cell specifications remain
  pending. The conditional hookup is in `docs/power-setup.md`.
- Flashed on COM11 and checked the Battery screen. The gauge was
  unavailable on the test setup, so live telemetry and charge operation
  still need the physical cell and charger connections verified.

## 2026-12-12 — Low-power timeout

- Kept saver-based timeout timing and the stay-awake behavior of live
  diagnostics. Changed the idle path to explicit light sleep with
  per-pin GPIO wake and a timer scheduled at the SD poll deadline.
- Disabled the panel, backlight and NeoPixel before sleeping. Restored
  the current frame before turning on the backlight. The first wake
  input is consumed and SD toasts also wake a timed-out display.
- Native mocks exercised timer-only wake, notification wake, GPIO
  press swallowing and the fallback when the SDK rejects sleep.
  Physical SD hotplug still needs hands-on verification.
- PlatformIO built and flashed successfully on COM11. Serial emitted
  display off, power light sleep confirmed and display awake. Took a
  framebuffer capture after resume. Battery screen still showed gauge
  unavailable in the USB setup. Flash 93.4%, static RAM 38.3%.

## 2026-12-12 — SD icon size and gauge pads

- Raised the generated status-bar SD mask height to 20 px for normal
  and removed states. The status bar centers the height dynamically.
- Identified the two round Bat/GND pads in the user's MAX17048 photo and
  added safe solder and polarity checks to the power setup guide.
- PlatformIO build passed. Both generated masks are 17 × 20 inside
  the 32 px bar. The new build remains local while hardware wiring is
  being changed.
