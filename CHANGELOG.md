# CHANGELOG

Dated, human-readable log of what changed and why. Append, don't rewrite
old entries. This is the project's long-term memory — more durable than
any single AI's context window.

## 2026-12-13 — Claude (Opus 4.8) — sorted lists hold selection across re-sort
- The sorted/aggregated lists re-order live (WiFi scan by RSSI each scan; BLE
  "Vendor summary" and WiFi "Vendor summary" by count every frame), which moved
  an index-based selection onto a different entry. Now each tracks the selected
  item by identity and restores it (and its screen row) after the re-sort:
  * WiFi Scan networks — by SSID (or BSSID for hidden networks).
  * BLE Vendor summary / WiFi Vendor summary — by vendor name.
  Verified on COM11: the WiFi Vendor list visibly reshuffled (top entry changed,
  rows dropped off) while the highlight stayed on the same vendor; WiFi scan kept
  its selected network across a rescan.
  (The plain device/AP/station lists append new entries at the bottom, so they
  already keep selection and were left as-is.)

## 2026-12-13 — Claude (Opus 4.8) — list drift fixes + jammer detection rework
- Fixed the real cause of the highlighted row still drifting down under incoming
  packets:
  * With a filter active, add() bumped the cursor for EVERY new packet, including
    ones filtered out of view — so each non-matching packet walked the highlight
    down. Now the viewport only shifts for packets actually shown (counts ==
    matches(p)). Applied to all three feeds (nRF24 / WiFi / BLE). Verified on
    COM11: filter on, 9 matching frames added amid background traffic, highlight
    held exactly in place.
  * The ring filling up let keepVisible clamp the viewport while the cursor kept
    climbing, sliding the selection off. Raised feed capacities to 1024 entries
    each (PSRAM) so a session effectively never fills.
  Note: the sorted lists (WiFi scan, BLE nearby) still re-sort on new data — a
  separate identity-tracking fix, not yet done.
- Jammer detector detection reworked for sensitivity + fewer false alarms:
  * Was: HOT=75%, Broadband needed 25 channels, Carrier needed 90% — a narrowband
    jammer on a couple channels could never trigger.
  * Now: a channel is "elevated" at 40% duty; a few channels "pinned" (elevated
    several windows running — continuous, unlike bursty WiFi) in a narrow run
    (<= 6 ch, narrower than a WiFi channel) => Narrowband jamming likely.
    Energy smeared across the band (>= 80 faint channels) OR energy in the
    2483-2525 MHz quiet zone (where no WiFi/BLE lives) => Broadband. Wide WiFi
    humps classify as Busy, not jamming.
  * Status now shows a severity colour: green clear / amber busy / orange
    narrowband / red broadband.
  * Added a 1 Hz serial diagnostic (band/hot/sustained/spread/peak + lit
    channels) to tune against a real jammer if one still slips past.
  * Fixed the graph frequency label (channels 0-125 = 2400-2525 MHz, not 2480).

## 2026-12-13 — Claude (Opus 4.8) — list pinning + jammer UI rework
- Live feeds (nRF24 Packet feed, WiFi Packet capture, BLE Packet capture) now
  pin the highlighted row: when you've scrolled off the newest item, incoming
  packets no longer drag your selection — the viewport scrolls in step with the
  cursor so the highlighted item stays put, while new packets pile up above. At
  the live edge (newest selected) it still auto-follows. Fix: advance the feed's
  scroll offset together with the cursor on insert. Verified on COM11 (16 frames
  arrived with the selection held exactly in place).
- Jammer detector UI reworked: the hero icon overlapped the stats card. Replaced
  with a clean header verdict + stats table + a real per-channel energy graph
  (2400-2480 MHz) so you can see where the energy sits. Verified on COM11.
- Note: during testing the physical encoder showed real knob input moving the
  cursor (count drifted ~16 detents); if the selection moves when the knob is
  untouched, that is encoder jitter (unconfirmed encoder model) to tune, separate
  from the pinning fix above.

## 2026-12-13 — Claude (Opus 4.8) — BLE advertising capture (reconstructed PCAP)
- New "Packet capture" app under Bluetooth > Sniffers. Rides the passive BLE
  scan engine (receive-only; no SCAN_REQ). New capture ring in ble_sniff.cpp
  (bleCaptureBegin/End/Pull, BleCapFrame) stores each advertisement's real AdvA,
  address type, event type, RSSI and advertising-data bytes.
- Save writes /bluetooth/captures/capture_NNNN.csv + .pcap. The PCAP is
  DLT_BLUETOOTH_LE_LL_WITH_PHDR (256): the AdvA + AdvData are the real captured
  bytes; the access address (0x8E89BED6), PDU header and a zero CRC are
  reconstructed (the controller strips them), and the pseudo-header marks the
  CRC unchecked. Opens in Wireshark's btle dissector. Chosen by the user over a
  CSV-only option, understanding the framing is reconstructed.
- Live list (address + name/event + RSSI), details (address, type, event, name,
  signal, adv data), address filter, BOOT-hold save.
- Builds clean (flash 25.1%). Not yet flashed: COM11 still de-enumerated.

## 2026-12-13 — Claude (Opus 4.8) — 2.4 GHz jammer detector
- New "Jammer detector" under 2.4 GHz > Receivers. Sweeps all 126 channels with
  the nRF24 energy detector (RPD), smooths per-channel duty, and flags broadband
  jamming (many channels sustained-hot) or a pinned carrier vs bursty normal
  traffic. Energy-only likelihood, receive-only, no transmit. Shows a status
  verdict plus band energy, hot-channel count and the peak channel/level.

## 2026-12-13 — Claude (Opus 4.8) — WiFi packet capture (PCAP for Wireshark)
- New "Packet capture" app under WiFi > Sniffers. Rides the existing passive
  promiscuous engine (so channel hopping + radio teardown use the proven
  sniffStart/sniffStop path), with a new raw-frame capture ring in the engine
  (src/wifi_sniff.cpp: sniffCaptureBegin/End/Pull, CapFrame, 256-byte snaplen,
  FCS stripped). Captures every frame type (mgmt/data/ctrl), receive-only.
- Live grouped list (by transmitter), per-frame details (type, transmitter +
  vendor via OUI, receiver, channel, signal, length, payload), knob-hold to
  filter by transmitter, BOOT-hold to save.
- Save writes /wifi/captures/capture_NNNN.pcap (libpcap DLT_IEEE802_11 = 105,
  opens in Wireshark) + a .csv summary (time,channel,rssi,type,src,dst,len).
- Cleaned the -Wvolatile deprecation warnings on the engine ring counters.
- Builds clean (flash 25.0%). NOT yet flashed/verified on hardware: COM11
  de-enumerated after a reset toggle and needs a USB replug.

## 2026-12-12 — Claude (Opus 4.8) — flash headroom, Attacks icon, SD-X toast, warning
- Flash space (was 94.1% of a ~3.3 MB board-default app partition, the #1
  blocker for new features): added a custom `partitions.csv` for the full 16 MB
  flash — single 12 MB factory app, nvs kept at 0x9000 so saved settings
  survive. Firmware now uses ~25%. Built, flashed and confirmed it boots with
  settings intact on COM11.
- Attacks icon (WiFi/BLE/RF "Attacks" cards) redrawn: the old interrupted-arc
  stubs + lopsided bolt read as clutter; replaced with a clean upward WiFi fan
  and a lightning bolt struck through a cut gap. Regenerated assets, verified on
  COM11.
- "Nothing to save" (and the other save-time SD errors) in the Packet feed now
  use the SD-card-with-X icon instead of the plain SD icon.
- Fixed the -Wformat-truncation warning in app_rf24 bands() (label buffer 12->16).
- Deep-analysis review of main.cpp / render / ui / platformio found no bugs: the
  core is sound (PSRAM diff-flush renderer, coalesced encoder input, no blocking
  delays in loop, dirty-redraw with partial-row flush, -O2). Remaining:
  WiFi/BLE live packets need the ESP32-S3 radios (nRF24 can't demodulate them);
  the CORE_DEBUG_LEVEL "redefined" warning is a benign PlatformIO duplicate-define.

## 2026-12-12 — Claude (Opus 4.8) — packet filter, SD save (CSV+PCAP), battery fix
- Battery top bar: the percentage sat ~1.5 px above the icon; nudged the label
  down so digits center on the icon. Verified on COM11.
- Packet feed filtering: knob-hold filters to the selected device's 5-byte
  address (hold again or BOOT to clear); header shows the filter and a
  best-effort vendor (OUI lookup, labeled a hint). Details gained a Vendor row.
- Packet feed SD save: BOOT-hold writes the shown packets (filter-aware) to
  /nrf24/captures/capture_NNNN.csv and .pcap. The PCAP is standard libpcap,
  DLT_USER0 (147), records = [chan,rate,pid,addr5]+payload — opens in Wireshark.
  Verified the control on COM11 (empty -> "Nothing to save"). Docs updated.
- Still needs a real ESB device near the board to confirm live capture and a
  populated save/import; no transmit on our side.

## 2026-12-12 — Claude (Opus 4.8) — real ESB packet capture
- Replaced the V2/SBT2 placeholder "Packet feed" with a genuine nRF24
  pseudo-promiscuous sniffer that captures REAL Enhanced ShockBurst packets
  from any device. The user asked for "real packets, nothing fake ... every
  2.4 GHz packet not some special packet."
- New `include/esb_decode.h`: pure, host-testable `decodeFrame()` that ports
  Bastille's nrf-research-firmware (src/radio.c, GPL-3.0) — two-pass 1-bit
  shift reconstruction + CRC-16-CCITT (0x1021, init 0xFFFF) over address +
  9-bit PCF + payload. Only CRC-valid frames pass, so RF noise is rejected.
- `rx24` engine: `startSniffer()` (2-byte sync 0x00AA, SETUP_AW=0, EN_AA off,
  CRC off, RX_PW 32) and non-blocking `pollSniffer()` (tune → dwell → drain →
  hop, alternating 2M/1M). Receive-only; no transmit path (AGENTS.md scope).
- `app_rf24.cpp` Packet feed shows real address / channel / rate / length,
  groups identical frames (OR-ing the receiver mask into a copy count), and
  details show PID and payload hex. Honest "Listening / 0 packets" empty state.
- CSV schema is now real (`time_ms,address,channel,rate,pid,length,receiver,
  payload`); parser rewritten; docs/packets.csv header-only; menu subtitle
  updated. Purged all SBT2/V2-test/Demo strings from code and docs.
- Host test (Python port of esb_decode.h): valid accepted, corrupted/noise
  rejected (noise ~0.005%). Build 94.0% flash / 42.6% RAM; flashed COM11; all
  3 NRF24 detected; promiscuous capture + empty state confirmed on device.
- Hardware ceiling noted: an nRF24 only demodulates GFSK ShockBurst, so it
  cannot capture WiFi/BLE — "every 2.4 GHz packet" = every ESB packet.
- Still open (milestone 2): live-device capture check, battery top-bar
  alignment, vendor/address filtering, SD save (CSV + Wireshark PCAP).

## 2026-12-09 — Claude (Sonnet 5.5)
- Created the `ProjectSkullBreakerV3` project folder (clean slate, not a
  branch of the existing v1/v2 trees found elsewhere on this machine).
- Set up the cross-AI collaboration/handoff system: `AGENTS.md` (protocol
  any AI reads first), `STATUS.md` (live "what's happening now" doc),
  `TASKS.md` (open task list), `.ai/state.json` (machine-readable mirror
  of STATUS.md), and this changelog.
- `git init`'d the folder so history itself becomes a durable record.
- No firmware/application code written yet — this session was scaffolding
  only.
- Pushed to GitHub as a **private** repo:
  https://github.com/Arxhsz/ProjectSkullBreakerV3 — this is now the live
  copy other AI tools (ChatGPT, etc.) can connect to via a GitHub
  connector for real read access to current state.

## 2026-12-09 (later) — Claude (Sonnet 5)
- User decided: **v3 starts fresh**, nothing ported from v1/v2.
- Added a minimal PlatformIO skeleton to prove the toolchain: `platformio.ini`
  (`esp32-s3-devkitc-1`, Arduino framework, placeholder board/pins) and
  `src/main.cpp` (serial boot message + heartbeat, no feature code).
  Not yet build-verified (`pio run` hasn't been run from this session).

## 2026-12-09 (later still) — Claude (Sonnet 5)
- Read the user's actual AliExpress order history (via computer-use,
  screen-reading only) to confirm real hardware instead of guessing:
  ESP32-S3-N16R8, a 3.5" SPI TFT (ST7789V/ST7796S driver family,
  320x480), a MAX17048 battery fuel-gauge module (easy to mistake for a
  rotary encoder from thumbnails alone — it is not one), 3x EByte
  E01-2G4M27D NRF24L01+ PA/LNA radios, an Adafruit 4682 microSD
  breakout, and 2x TPS63802 buck-boost modules. No rotary encoder
  appears in the visible order history; user says they already have one,
  exact model unconfirmed.
- Added `include/pins.h` with the full pin map for the above, plus a
  standard EC11-style rotary encoder (A/B/SW) pending model confirmation.
- Decision: TFT + microSD + all 3 NRF24L01 radios share one physical SPI
  bus (SCK/MOSI/MISO) with individual CS/CE pins per device — standard
  practice, not a conflict. Recorded in STATUS.md and in the pins.h
  header comment.
- Wired `#include "pins.h"` into `src/main.cpp` (still no driver code).

## 2026-12-09 (evening) — Claude (Sonnet 5)
- Built and flashed the skeleton to the real board over COM11
  (CH343 USB-serial). Confirmed via `pio device monitor`: chip is
  ESP32-S3 (QFN56, rev v0.2), 8MB embedded PSRAM — matches the
  ordered N16R8. Boot message prints correctly.
- Build stats: RAM 6.6% (21,600/327,680 B), Flash 8.1% (269,829/3,342,336 B).

## 2026-12-10 — Claude (Sonnet 5)
- Added real display init (Arduino_GFX, ST7796 driver, 320x480) with a
  color-cycle + text test. First build used the raw `Arduino_ESP32SPI`
  bus class — switched to `Arduino_HWSPI` instead (wraps the standard
  Arduino `SPIClass` with `is_shared_interface=true`) because the raw
  class owns the SPI peripheral directly and doesn't coordinate with
  other devices on the same physical bus (SD card, radios). Important
  detail: `Arduino_HWSPI::begin()` calls `SPI.begin(sck, miso, mosi)` on
  the *shared* global SPI object, so the display's bus constructor must
  be given the bus's real MISO pin even though the display itself has
  no MISO wire — otherwise the shared bus's MISO would be left
  unconfigured and the SD card couldn't read data back. See the comment
  in `src/main.cpp`.
- Added SD card init (`SD.begin(PIN_SD_CS, SPI)`, same shared bus) and
  rotary encoder reading (`ESP32Encoder`, half-quad A/B + push-button on
  `PIN_ENC_SW`).
- Fixed a build error: Arduino_GFX's color constants are `RGB565_BLACK`,
  `RGB565_RED`, etc. — not plain `BLACK`/`RED` like Adafruit_GFX.
- Built and flashed to the real board (COM11). Result: display init
  returns OK (software-level only — not yet visually confirmed by the
  user), SD init FAILS as expected (no SD card/breakout physically wired
  yet — only the screen is connected right now), encoder attached in
  software (also not yet physically wired to test).

## 2026-12-10 (later) - Claude (Sonnet 5)
- Added PWM backlight dimming on PIN_TFT_BL using the ESP32's LEDC
  peripheral (ledcAttach/ledcWrite, Arduino-ESP32 core 3.x API,
  5kHz/8-bit). No extra hardware needed - any GPIO can drive LEDC.
- Wired it to the rotary encoder as a live test: turning the encoder now
  maps directly to backlight brightness (0-255, clamped), printed over
  Serial each change. This also doubles as a real test of the encoder
  once it's physically wired.
- Built and flashed to the real board. Boots clean, backlight PWM
  attaches successfully. (Board briefly dropped off COM11 mid-session -
  user reconnected it, reappeared fine, no firmware issue.)

## 2026-12-10 (encoder/SD debug) - Claude (Sonnet 5)
- Fixed encoder brightness bug: one physical click was jumping straight
  to full black. Root cause: brightness was computed as `count * 4`
  (absolute, scaled) instead of incrementally; a single click's contact-
  bounce burst, multiplied by 4, swung past 0 and clamped to black on
  the first turn. Switched to incremental, clamped-step brightness
  (delta per loop, capped at +/-8). Confirmed on real hardware: clean
  -1/+1 per click now.
- Fixed a PCNT driver error ("_pcnt_set_filter_value... driver error"):
  was calling encoder.setFilter() BEFORE attachHalfQuad(), but the PCNT
  hardware unit doesn't exist until attach() runs (attach() already
  applies its own default filter internally). Moved setFilter() to after
  attachHalfQuad() and bumped it to 500 for extra bounce margin on this
  specific EC11-style encoder.
- SD card: added CS/SCK/MOSI/MISO pin printout and a 400kHz fallback
  retry (long breadboard leads are a common cause of init failure at
  full speed). User confirmed physical wiring + card inserted, but it
  still fails at both speeds. Not resolved yet - see STATUS.md/TASKS.md
  for the next things to check (different card, meter-check CS/DI/DO
  aren't swapped, 3V/GND continuity on the breadboard).

## 2026-12-10 (SD isolation test) - Claude (Sonnet 5)
- User confirmed the display DOES physically render ("SD: FAIL" visible
  in red text on the real screen) - display/bus wiring is good, this
  earlier open question is now resolved.
- User tried 3 different microSD cards, all confirmed working on a PC;
  all fail identically on this build. Rules out bad cards.
- Temporarily replaced src/main.cpp with an SD-only isolation sketch (no
  display/encoder code at all) to rule out bus-sharing/contention as the
  cause. Result: SD.begin() still FAILS at both default and 400kHz
  speeds, fully isolated. Rules out bus sharing too.
- Conclusion: remaining likely causes are a physical wiring/breadboard-
  contact fault, a power delivery issue, or a dead SD breakout board -
  none of which can be diagnosed further from code. Physical checks
  (meter continuity + voltage, fresh breadboard spot) handed off to the
  user; see TASKS.md.
- IMPORTANT: src/main.cpp now holds this temporary isolation test, NOT
  the full firmware. The full display+SD+encoder+backlight version is
  the previous commit in git history - restore it once SD is sorted.

## 2026-12-10 (raw SPI probe) - Claude (Sonnet 5)
- Bypassed the Arduino SD library entirely with a raw SD-over-SPI CMD0
  (GO_IDLE_STATE) probe directly in main.cpp, combined back with the
  full display+encoder+backlight firmware so the result shows on-screen
  (not just serial): "SD PROBE: OK/FAIL" + the raw response byte.
- Result on real hardware: 0xFF (no response) on GPIO48, matching the
  earlier isolated-library-failure result exactly. Confirms this is a
  genuine electrical non-response from the card, not a software/library
  issue - CMD0 is about as low-level as SD communication gets.
- Leading theory: MISO (GPIO13/DO) is the one signal in this whole
  build that's never been proven to carry real data (display has no
  MISO; CS was already swapped to a different GPIO and still failed
  identically). Asked user to reseat the SD breakout and replace the
  DO/MISO jumper wire specifically.

## 2026-12-10 (NeoPixel + CS pin move) - Claude (Sonnet 5)
- User confirmed the onboard LED is a NeoPixel (addressable RGB),
  confirmed UART activity during card insert/remove was just normal
  traffic (not a reset), and confirmed the SD breakout is the genuine
  Adafruit 4682 with standard labeled pins (3V/GND/CLK/DO/CMD-SI/D3-CS/
  D1/D2/CD) matching what we already had wired.
- Reseated the SD breakout to a different breadboard location: still
  0xFF on the raw probe, no change.
- Added Adafruit NeoPixel library + onboard RGB LED brightness control,
  tied to the same encoder-driven brightness value as the screen
  backlight (turning the knob now dims both together, fixed white color
  for now).
- Moved PIN_SD_CS from GPIO48 to GPIO9 permanently in include/pins.h,
  since GPIO48 is the onboard NeoPixel's data pin. Not the cause of the
  SD failure (already proven - GPIO9 gave the same 0xFF earlier), just
  avoids sharing a pin with an onboard peripheral going forward. Moved
  PIN_I2C_SCL from GPIO9 to GPIO18 to avoid the resulting conflict.
- Built and flashed; boots clean, SD raw probe still 0xFF on GPIO9 as
  expected (unchanged from the earlier isolated test on that same pin).
- Asked user for a close-up wiring photo (ESP32 header + SD breakout
  both visible) to visually verify pin assignment, since every
  remote-diagnosable cause (cards, CS pin, bus sharing, power, basic
  continuity, reseating) has now been ruled out. Still outstanding.

## 2026-12-10 (Adafruit docs review) - Claude (Opus 5.5)
- Read Adafruit's 4682 learn guide (learn.adafruit.com/adafruit-microsd-spi-sdio,
  Pinouts page). Key facts:
  - SPI pads are labeled CLK, SI (= MOSI, also marked CMD), SO (= MISO,
    also marked D0), CS (also marked D3). 3V-only, no regulator, no
    level shifters. D1/DAT2 are SDIO-only. DET reads HIGH when a card
    is inserted (4.7k pull-up), GND when empty.
  - "Pull ups are provided on all SPI logic pins."
- CORRECTION to earlier entries: the 0xFF raw-probe result does NOT
  indicate a floating/disconnected MISO wire. The board's own pull-up
  holds SO high whenever the card isn't talking, so 0xFF just means the
  card never answered CMD0. The suspect side is the card's INPUTS
  (SI, CLK, CS), not MISO.
- Likely root cause: earlier wiring instructions in this project told
  the user to wire "DI" and "DO", labels that don't exist on this
  board. The real pads are SI/SO, and "D1" (an SDIO-only pad) sits right
  next to them with a near-identical silkscreen. MOSI landing on D1
  would match every symptom (display fine, continuity fine, 3.3V fine,
  all cards and CS pins fail). Asked the user to re-check using the
  board's own labels.
- Next step if that isn't it: a pin-walk test (drive CS/CLK/SI high one
  at a time, user meters each pad) to prove each wire lands on the
  intended pad.

## 2026-12-10 (SD card fixed) - Claude (Opus 5.5)
- Root cause found: the MOSI wire (GPIO11) was on the breakout's D1 pad
  (SDIO-only) instead of SI. User moved it; raw CMD0 probe returned 0x01.
- Replaced the raw probe with real `SD.begin(PIN_SD_CS, SPI, 4 MHz)`
  (1 MHz fallback). Screen shows mount status, card type/size and a
  write/read test result. Raw probe kept as a fallback diagnostic only.
- Verified on hardware: SDHC 7680 MB, mount OK, write/read PASS, root
  listing shows the card's existing files.
- Rewrote STATUS.md and TASKS.md (they were stale), updated state.json.

## 2026-12-10 (menu UI shell) - Claude (Opus 5.5)
- User asked for the UI to enter features, not the features themselves.
- Added menu engine (include/ui.h, src/ui.cpp) and an editable layout
  file (src/menus.cpp). Turn = move, press = open, hold = back. Features
  are placeholder screens ("Not built yet").
- Brightness moved from "knob always dims" to Settings -> Brightness
  (min 8/255 so the UI stays visible). NeoPixel still follows it.
- Boot shows the SD summary for 1.5 s, then the main menu.
- Built, flashed, boots into the menu. Not yet hand-tested with the knob.

## 2026-12-10 (UI redesign) - Claude (Opus 5.5)
- Knob: 2 encoder counts per detent (it moved on half a click). BOOT
  button (GPIO0) is now Back; knob press is Select only.
- Enabled the 8 MB octal PSRAM (qio_opi). Full-frame SPI push = 79 ms, so
  the new renderer diffs a PSRAM back buffer against a front copy and
  pushes only changed 16-row bands.
- Asset pipeline (tools/gen_assets.py): user's real logo PNG downsampled
  to alpha masks; crack split out (nocrack - crack reproduces the logo
  within 1/255); icons drawn in code at 4x; Inter + JetBrains Mono fonts
  (OFL, licenses committed).
- New UI per the user's spec: Modern List + Classic V2 layouts, 5 themes,
  near-black background, Settings > Appearance (theme, layout), saved in
  NVS. About screen. NeoPixel shows the theme color.
- Splash: clean re-do of the user's reference GIF without the drifting:
  fade in, crack grows, 3 mirrored wave pulses, fade out; 1250 ms loop,
  seamless. 2 loops + final pass, then boot screen with real init lines.
- Fixed: last wave pulse froze on the boot screen (now ends by the hold
  point, enforced with a static_assert).
- Verified with screenshots captured from the board over serial
  (docs/ui/). Not yet hand-tested by the user.
- Follow-up: verified settings survive a hard reset (Purple + Classic came
  back; restored defaults after). Added serial logging for knob steps,
  knob press and BOOT so physical-control issues can be diagnosed. Splash
  measured live at ~23 fps. Cleaned stale lines out of STATUS.md.

## 2026-12-10 (splash fixes from user feedback) - Claude (Opus 5.5)
- Panel showed inverted colors: ST7796 now constructed with ips=false.
- Splash waves overlapped each other: replaced with 3 fixed concentric
  signal bars per side (13.5 px gaps) that light inner->outer and go dark.
- Skull no longer fades out between loops: fades in and cracks once,
  then only the bars cycle (3x); last cycle leaves the bars lit.
- Boot composition (bars, skull, title, init lines, progress bar)
  centred vertically and horizontally.

## 2026-12-10 (UI pass 2, from user feedback) - Claude (Opus 5.5)
- Fonts: Russo One / Chakra Petch / Share Tech Mono (OFL, downloaded with
  the user's OK from github.com/google/fonts). V3 wordmark traced from the
  user's image.
- Classic V2 rebuilt from the real V2 repo (pixel font, greys, rows,
  cards, footer); 3x2 home grid with Files.
- Ghost White theme, light mode, Settings regrouped: Display / LED /
  Storage / Battery / System. Generic Option/Slider/Toggle/Action items.
- Storage: card info (cached used/free), file browser, remount, live
  unplug detection.
- Boot: slower splash, real init steps with spinners and OK/FAIL/NC,
  scrolling log, failures don't block. Fixed: long red values lingered
  outside the log column when it scrolled.
- New SD and tools icons, hover animations, battery placeholder.
- Display toggles: invert colors, rotate 180. Screen timeout. LED effects.

## 2026-12-10 (UI pass 3) — Claude (Opus 5.5)
- Screen savers: new `saver.h/.cpp` with Skull / Matrix / Starfield / Radar,
  settings `saver` + `saverWait` (15 s default), Display menu items incl.
  "Preview saver". Skull saver reuses the splash renderer
  (`splashSaverRender`).
- Screen-off timeout gained "15 sec"; NVS key renamed `timeout` → `tmo`
  with migration so existing values keep their meaning.
- New pixel-exact SD status icon (`SD_STATUS`, 18x22, from gen_assets.py)
  with a red slash when the card is pulled.
- Notification banner replaces the bottom toast (slide-in, error = red).
- Storage: "Set up folders" and "Format card" (FatFS f_mkfs via
  `sdcard_init`, then remount + folder tree + README.txt). Busy card
  (`uiBusy`) while blocking. Format not exercised on hardware yet.
- Boot summary on failure now says "n FAILED - continuing" (boot never
  waits for a press).
- Serial debug: `v`, `1`-`4`, `h`; key commands now go through
  `inputWake()` like real input.


## 2026-12-10 — Claude (Opus 5.5)
- Set up permanent Mac working copy at `~/ProjectSkullBreakerV3`, cloned
  from GitHub. Sync between machines: `git pull` before work, `git push` after.

## 2026-12-10 (UI pass 4) — Claude (Opus 5.5)
- Project now lives on Windows at Documents\Skull Breaker V3\ProjectSkullBreakerV3
  (relinked to GitHub with git init + fetch + reset).
- SD icon redrawn from V2's drawStatusBar design (outline, clipped corner,
  contacts, "SD"), 22x20 pixel art; same art used for ICON_SD.
- New screen savers: Hyperspace, Pixel Drift, Bounce (new LOGO_MID mask),
  Retro Grid. Saver enum appended (stored index stays valid).
- Performance: all savers rewritten to draw incrementally; Skull bars are
  pre-rendered masks; Radar uses an angle table + background copy in
  PSRAM; Retro Grid restores only the rows its lines used. rd::flush()
  pushes per 8x16 cell runs. Before -> after: Skull 21 -> 60 fps,
  Starfield 10 -> 41, Radar 5 -> 42, Matrix ~20 -> 61.
- Build flag -O2 (was -Os).

## 2026-12-10 (WiFi module, part 1) — Claude (Opus 5.5)
- Hyperspace saver: removed the white centre flash; speed now eases to a
  random new target (crawl .. full jump) every 1.5-4 s.
- New app framework: ItemKind::App / AppSpec + include/ui_kit.h (public
  drawing kit wrapping ui.cpp's row/header/footer/table code). Rows can
  show signal bars. rd::line() (anti-aliased) added to the renderer.
- WiFi: scan engine (src/wifi_scan.cpp), Scan networks (list, details,
  live signal monitor, save CSV to SD) and Channels analyzer
  (src/app_wifi.cpp). Passive only. FONT_BIG gained "-".
- Main menu WiFi now opens a WiFi submenu (3 placeholders for the next
  passive tools).

## 2026-12-10 (WiFi UI sections) — Claude (Opus 5.5)
- WiFi split into Sniffers (passive) and Attacks sections, clearly
  separated (researched Marauder, ESP32-DIV, SB v1 + v2 sniffer sets).
- Sniffers: Scan networks + Channels built; 11 passive placeholders.
- Attacks: new ItemKind::AttackStub draws a red "interface only - does not
  transmit anything" screen. No attack/transmit code — UI mockups only.

## 2026-12-10 (passive sniffers + input/perf) — Claude (Opus 4.8)
- Built ALL passive WiFi sniffers over a new promiscuous engine
  (src/wifi_sniff.cpp): probe requests, beacons, stations, deauth detector,
  packet monitor, EAPOL/PMKID, pwnagotchi detect, hidden SSIDs, security
  overview, vendor summary (src/app_wifi_sniff.cpp). Receive-only.
- v2-style graphs: line rate-graphs, type-breakdown bar, per-channel bars,
  security/vendor bar charts. Small built-in OUI vendor table.
- Removed Wardrive (needs GPS we don't have).
- Beacon security now parsed (RSN/WPA IEs) - no longer all "Open".
- Long-press controls (AppSpec.hold); Scan networks: knob-hold = save CSV,
  BOOT-hold = rescan; removed the Scan again / Save to SD list rows.
- Scan + sniffer lists keep the screen awake (no timeout/saver while open).
- Display SPI 40->60 MHz for faster full-screen flush / snappier scrolling.

## 2026-12-10 (SSID grouping and Modern Compact) — Codex

- Completed Claude's SSID grouping in Scan Networks and Beacons. Named
  groups show their observed channels and strongest AP. Hidden APs get
  individual rows, and the CSV retains a record for each AP.
- Added Modern Compact, which combines the V2 home grid and eight visible
  list rows with the modern accent colors and fonts.
- Scan and beacon selection changes repaint two rows when the viewport
  stays put. Added serial command `T` to time the next 20 UI frames.
- Built and flashed the ESP32-S3 on COM11. See `.ai/WIP.md` for the
  source and on-device verification.

## 2026-12-10 (visual refinement) — Codex

- Adapted the V2 thermal waterfall and channel graph shapes. Packet
  Monitor renders real channel sweeps, the rate trace and the traffic mix.
- Replaced the old display fonts with Inter and JetBrains Mono. Tightened
  both modern layouts, removed Classic V2 and migrated its settings.
- Centered the skull and faded in the title and V3 wordmark during the
  final bar pulse. The logo stays aligned as hardware diagnostics begin.

## 2026-12-10 (V2 waterfall and dashboard polish) — Codex

- Matched the actual V2 WiFi waterfall algorithm from `d537fe3`: continuous
  thermal colors, overlapping channel peaks, held channel samples and
  interpolated history.
- Matched the microSD icon across the status bar, menus and notifications.
- Improved Security Overview totals and chart alignment. The sniffer
  classifies advertised RSN authentication suites and keeps unknown data
  separate from Open.

## 2026-12-10 (Channels view switch and WiFi cards) — Codex

- Added the shared V2 waterfall to Channels. A knob press changes views
  and switches the radio between network scanning and receive-only sampling.
- Enlarged the Sniffers and Attacks menu choices for both layouts and
  added the shield-and-bolt Attacks icon.

## 2026-12-10 (channel coverage and display timing) — Codex

- Matched scan and waterfall coverage to the ESP32-S3 driver's channel
  range and applied it to the graphs and status labels.
- Removed the WiFi card icon tiles and switched Attacks to a reticle.
- Anchored the screen-off delay to saver activation, or to last
  activity when the saver is off.

## 2026-12-10 (Attacks icon) — Codex

- Replaced the reticle with fractured WiFi arcs that echo the skull logo.

## 2026-12-10 (numbered menus and MAC vendors) — Codex

- Replaced Sniffers and Attacks row icons with V2-style numbers.
- Used Oxanium for display lettering and added distinct Settings glyphs.
- Embedded IEEE MA-L, MA-M, MA-S and IAB vendor prefixes. Scan and
  beacon rows, AP details and Vendor Summary use longest-prefix lookup.

## 2026-12-10 (BLE sniffers) — Codex

- Added receive-only advertiser discovery and details, a live advertisement
  monitor and a manufacturer summary with Bluetooth SIG Company IDs.

## 2026-12-11 (Bluetooth menus and SD hotplug) — Codex

- Matched the WiFi card layout and numbered submenus in Bluetooth. Added
  an analyzer, RSSI distribution, service advertiser list and company ID
  filter. V2's seven BLE attack names are interface previews.
- Added SPI hotplug checks so a supported SD card mounts on insertion
  during runtime. Files refreshes on mount changes. Failed mounts back
  off while the same card remains detected.

## 2026-12-11 (BLE radar, vendor search and file actions) — Codex

- Added BLE Radar with rough RSSI ranges and a live device picker.
  BLE Analyzer switches between summary and a WiFi-style RSSI waterfall.
- Added full Bluetooth registry search and persisted Company ID favorites.
- Added safe rename conflict handling, paging, batch selection and
  confirmed deletion to Files.
- Applied the boot wordmark's Oxanium family to interface lettering and
  fixed serial Home to run the open app's exit callback.

## 2026-12-11 (status icons and Files selection) — Codex

- Placed the high-contrast mounted microSD indicator beside the skull.
  Updated the Bluetooth glyph, its hover animation and the Attacks icon.
- Added in-place file and folder checkboxes. Holding the knob checks the
  first item or exits selection. Double press exposes inline actions,
  and Rename is available when exactly one item is checked.

## 2026-12-11 (microSD, warning and arrow glyphs) — Codex

- Redrew the supplied microSD design as a mirrored outline with legible SD
  lettering and three evenly spaced contacts. The removed state uses a red
  card with an X in its body.
- Cleaned up the boot warning triangle and the curved arrows used for
  rotation, remounting and restoring defaults.

## 2026-12-11 (radio comparison and snapshots) — Codex

- Added WiFi channel comparison with normalized receive activity, overlap
  counts and strongest APs. Added persisted SSID pins and scan history.
- Updated BLE Radar with freshness, vendor and a sampled signal trend.
  Added advertisement filters for RSSI, connectable status and 16-bit services.
- Added versioned aggregate SD snapshots with Files viewing and comparison.

## 2026-12-12 (fuel gauge) — Codex

- Added read-only MAX17048 voltage, state of charge, and estimated trend.
- Replaced the Battery placeholder and connected the top-bar indicator
  to the sampled percentage.
- Documented the module connections and charger identification needed
  for the physical power setup.

## 2026-12-12 (light-sleep timeout) — Codex

- Changed Display timeout from backlight-only blanking to ESP32-S3
  light sleep, with the panel and NeoPixel off.
- Added input wake without replaying the input. SD insertion and
  removal notifications restore the display after timer checks.

## 2026-12-12 (SD icon size and gauge pads) — Codex

- Enlarged both top-bar SD states from 16 to 20 pixels.
- Documented the pictured MAX17048 breakout's Bat and GND solder pads.

## 2026-12-12 — Charger sensing and live battery test

MAX17048 passed boot on COM11 (version 0x0012, 4148 mV, 96%). Serial F and the Battery screen agree. GPIO39 senses an optional isolated active-low charger USB signal. Mock tests passed for debounce, removal, gauge recovery and signed trend. Physical charger detection awaits verified input pads and an interface.

## 2026-12-12 — Battery colors

Status battery and percentage fade from gray at 80% through yellow at 45%, orange at 25% and red at 10%. A positive MAX17048 trend estimates charging and shows green with a bolt. Both palettes passed host checks. COM11 flashed and verified gray at 95%. Live charging remains unverified.

## 2026-12-12 — Correct USB polarity

GPIO39 now senses the divider active-high with pull-down. COM11 flash verified. Plugged in read 4.238 V at 96%. Physical unplug showed Charger USB removed, 4.170 V and no bolt despite a lingering +11.2%/h. Mock tests passed both edges and boot states. Before further charging verify cell maximum voltage, charger specification and cell voltage by meter. GPIO39 reports input presence only.

## 2026-12-12 — System notices and sleep countdown

USB and SD notices share the gap between status icons for 2 s. App feedback uses the footer for 2.6 s. Notifications restart idle timing. Battery shows three-decimal cell voltage, session low/high since boot or gauge recovery, trend, USB and time to light sleep. A five-second warning appears in the bar or over the saver. COM11 upload verified. Serial J previews USB status. Captured USB connected with all icons visible at 97% and 4.196 V. Host timer tests passed. Matrix saver counted from 5 to 1 and COM11 confirmed light sleep.

## 2026-12-12 — Center status notices and fade the bolt

Hardware messages use a centered pill at x=160 for 2.2 s, with 260 ms eased fades. The battery and percent stay fixed. The 15 px lightning slot fades together with the green tint. Verified COM11 upload and USB connected preview at 98%. Host tests passed both fades and measured all labels against 100% plus the bolt.

## 2026-12-12 — Battery alignment

Battery ends 14 px from the right edge in both states. The bolt fades in before the percentage. COM11 upload verified, USB undetected at 99%. Checked 0–100% with the longest notice, at least 10 px clearance.

## 2026-12-12 — Shared SPI startup

Prepared all radio CE low and CSN high before display and SD startup. COM11 upload verified. Display and SD OK, NRF24 #1–3 NC. Wire radio 1 per docs/nrf24-wiring.md with all power off, then check boot before adding others. Separate WiFi netstack callback error 12308 logged during boot despite MAC check passing.

## 2026-12-12 — Dedicated SPI3

TFT and SD on SPI2 (SCK 12, MOSI 11, MISO 13). All three NRF24s on SPI3 (SCK 40, MOSI 41, MISO 42). COM11 flashed. SPI3 initialized successfully, display and SD passed. All three radios reported NC. Power off, wire radio 1 per docs/nrf24-wiring.md and verify detection before adding the others. Prior WiFi callback error did not recur in this boot.

## 2026-12-12 — Radio diagnostics

Settings → Radios checks SPI3 on entry. Press to retest all five. COM11 boot, screen and knob recheck verified WiFi and BLE idle, NRF24 #1 online, #2 and #3 offline (FF/FF at 4 MHz and 1 MHz). Mock tests passed for slow retry, missing device, bus failure, restoration and recovery. Power off and check supply, ground, CSN 7/16 and the shared SPI3 branches to #2 and #3. Recheck after power-up.

## 2026-12-12 — Passive 2.4 GHz receivers

All three NRF24s passed SPI3 on COM11. Flashed 2.4 GHz Receivers (spectrum, expanded waterfall, noise, channel groups, V2 SBT2 counters) and ten inert Attacks previews. Verified all views and energy hits on hardware. Mock tests passed all eight module combinations, channel coverage, SBT2 filtering and shutdown. Next check reception with a known V2 diagnostic source. Energy bins do not identify devices or protocols.

## 2026-12-12 — Waterfall and packet groups

Replaced ESB receiver screen with a channel-grouped Packet analyzer for V2 SBT2 frames. Spectrum and Noise use the shared WiFi/BLE waterfall, V2 color scaling and visual decay. COM11 upload verified, three NRF24s detected, live waterfall and analyzer navigation tested. Host tests passed 126 groups, duplicate handling, reset and waterfall wrap. Live SBT2 frames still needed for hardware verification.

## 2026-12-12 — USB indicator and packet list

COM11 flashed. All three NRF24s passed boot. Verified five UI-only attack previews, analyzer empty state, tuning and clearing. Newest 128 V2 SBT2 test packets grouped by duplicate receptions, with sender radio number, mode and packet details. No unique device address in this format. Host tests passed duplicate merging, detail formatting, ring wrap and USB fades with zero trend. Live V2 frames and connected USB indicator remain unverified on this build.

## 2026-12-12 — Live frequency activity

Replaced test-only packet view with 2.4 GHz Activity analyzer. All 126 channels rotate across available receivers. Group by MHz, press for graph and hit statistics, turn to browse, hold knob to clear. COM11 boot detected three NRF24s. Verified 83 frequencies, details and clear/repopulation on hardware. Host tests covered all receiver combinations, burst boundaries and timer rollover. Gaps of 100 ms start new bursts. These are energy hits only.

## 2026-12-12 — All-channel packet feed

Receivers #4 Packet feed merges V2 SBT2 frames across channels 0–125. Hold knob for separate /nrf24/captures/packets.csv view. #5 Activity analyzer retains energy history. COM11 flashed, all three RX detected. Verified listening, clear, missing SD file and return to energy view. Host simulations passed all channel/receiver combinations, duplicate grouping, 128-entry wrap, sample CSV details and invalid input. Live V2 source and populated SD import still need hardware verification.
