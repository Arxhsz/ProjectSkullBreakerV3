# WIP handoff log (live — another AI can resume from here)

Keep this current as work proceeds. Newest notes at the top of each section.
This file is the step-by-step record the user asked for so a different AI can
pick up if usage runs out mid-task.

## Current task (2026-12-10)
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
8. TODO (LAST, user said finish everything else first) — New layout OPTION:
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
