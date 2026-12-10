# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-10
**Last updated by:** Codex
**Project phase:** Core peripherals, UI and WiFi diagnostics running on real hardware
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## ⚠️ In-progress / unstable
- Physical panel quality at 60 MHz and encoder/BOOT feel still need an
  on-device check. Serial screenshots come from the framebuffer.
- **UI pass 3 (2026-12-10): screen savers, SD formatter, notification
  banner.** Verified by device screenshots. **"Format card" was NOT run on
  hardware by Claude**; the user has since formatted their card on the
  device and the folder tree is there (verified in Files).
- **Big UI update (2026-12-10, 2nd pass) verified by device screenshots
  only.** Not yet confirmed by the user's hands: knob one-row-per-click,
  BOOT = back, live SD unplug detection (needs a real card pull), and
  which display fix they need (see open questions).

## WiFi module (first real feature, 2026-12-10)
- WiFi diagnostics use standard network discovery and receive-only
  monitoring. The Attacks menu contains interface stubs.
- `src/wifi_scan.cpp` engine: radio off unless a WiFi screen is open;
  async full scans (ch 1-13, hidden incl., ~1.6 s) and single-BSSID quick
  scans for the monitor; CSV save to /wifi/scans/scan_NNNN.csv.
- `src/app_wifi.cpp` screens (AppSpec, see "Apps" below):
  - **Scan networks**: list (signal bars, dBm, channel, security), Scan
    again, Save to SD → details (BSSID, channel, signal, quality,
    security) → **Signal monitor** (live dBm, quality bar, graph; keeps
    the screen awake).
  - **Channels**: analyzer, one hump per AP, auto-rescan every 4 s,
    least crowded of 1/6/11.
  - Split into two sections (like Marauder / ESP32-DIV / SB v1-v2):
    - **Sniffers**: Scan networks and Channels, plus the ten receive-only
      views committed in `f87f588`. See `.ai/WIP.md` for the screen list.
    - **Attacks**: `ItemKind::AttackStub` — menu + a red "Interface only -
      does not transmit anything" screen. NO transmit code exists (beacon
      spam, rickroll, deauth flood, probe flood, evil twin, evil portal,
      karma, channel switch). UI mockups only, per AGENTS.md scope.
- Verified on the device: 7-10 networks found, monitor tracks live RSSI.
- Scan Networks and Beacons group exact matching SSIDs into one row and
  show observed 2.4 GHz channels. Hidden APs get separate rows. Scan
  details and live signal use the group's strongest AP. The CSV and
  channel analyzer operate on the individual AP records.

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

## Apps (feature screens)
- `ItemKind::App` + `AppSpec` (include/ui.h): enter/exit/draw/tick/move/
  select/back/keepAwake. Apps draw with `include/ui_kit.h` (header, footer,
  rows incl. signal bars, lists, info tables, message) so they match both
  layouts automatically. Register in include/apps.h, link in menus.cpp.

## UI (shell — modules other than WiFi are placeholders)
- WiFi, Files (SD browser) and Settings work. Bluetooth, 2.4 GHz and
  Tools are `Placeholder` items.
- Screenshots: `docs/ui/` (captured from the real board).
- Controls: turn = move, knob press = select, **BOOT (GPIO0) = back**.
- Fonts (user asked for "scary and upbeat, not goofy"): Russo One
  (headings, logo text), Chakra Petch (menu text), Share Tech Mono (boot
  log, values). The V3 wordmark is traced from the user's image
  `assets/v3_wordmark_reference.webp`. All OFL, licenses in assets/fonts/.
- Layouts (Settings → Display → Layout):
  - **Modern List**: rounded cards, icon tiles, two-line rows (value on
    the 2nd line), pill switches.
  - **Modern Compact**: the V2 home grid and eight visible list rows with
    the modern fonts, accent colors, icons, and rounded selection.
  - **Classic V2**: rebuilt to match the user's real V2 repo
    (github.com/Arxhsz/Project-SKULLBREAKER-v2, src/ui/MainMenu.cpp and its
    GitHub Pages menu preview): V2's 5x7 pixel font (FONT_PX2/PX3), V2 grey
    palette (dark + light), hairline rows with outlined selection, thin
    chevrons, focus rail on cards, 3x2 home card grid scaled from V2's
    104x60 cards, "BOOT: BACK / SELECT: OPEN" footer (hints <= 5 letters
    or they collide).
- Themes: Toxic Yellow, Toxic Green, Cosmic Purple, Arctic Blue, Crimson
  Red, **Ghost White** (monochrome, = V2's look). **Mode: Dark / Light.**
  In light mode bright accents are darkened for text (`accentInk()`).
- Settings groups (V2-style): **Display** (brightness, theme, mode,
  layout, screen timeout, boot animation on/off, invert colors, rotate
  180), **LED** (on/off, color = theme or fixed, brightness, effect
  solid/breathe/flash-on-input), **Storage** (card info, browse files,
  remount), **Battery** (placeholder, gauge not wired), **System** (about,
  restart, restore defaults — both confirm first).
- All settings persist in NVS (`src/settings.cpp`, table of fields).
- Status bar: SD icon redrawn in V2's style (outlined card, clipped
  corner, contacts, "SD" letters; 22x20 pixel art `SD_ART` in
  tools/gen_assets.py, also used for ICON_SD). Dim = no card, red = pulled.
  Battery outline with "--%" placeholder.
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
- **Notifications**: banner slides in at the top (200 ms), holds 2.6 s,
  slides out. Accent fill = info/success, red = error (messages starting
  with `!`). Modern: rounded card with icon; Classic: full-width bar over
  V2's status bar.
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
- Boot: splash (~4.3 s, slower per user) → boot screen runs REAL steps
  with spinners: NVS, PSRAM 256 KB test, display, framebuffer, SD mount,
  controls stuck-check, LED, WiFi init (then off), BT controller (then
  off), NRF24 x3 write/readback probe, MAX17048 I2C probe. Results OK /
  FAIL (red) / NC (amber, "not connected"). Log scrolls (5 rows). A FAIL
  never blocks boot: it holds 2.5 s then continues.
- Live SD unplug: `storageCheckRemoved()` reads sector 0 every 1.5 s;
  on failure unmounts, toast "SD card removed", user remounts in
  Settings → Storage → Remount card.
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
  (logo, V3 wordmark, icons + hover-animation frames drawn in code,
  fonts, V2 pixel font). Re-run after changing assets. Never hand-edit gen/.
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
- MAX17048 battery fuel-gauge module (I2C/STEMMA QT) — NOT the encoder
- 3x EByte E01-2G4M27D (NRF24L01+ PA/LNA, SPI)
- Adafruit 4682 microSD breakout (SPI)
- 2x TPS63802 buck-boost modules (power only)
- Rotary encoder: EC11-style, exact model unconfirmed

## Decision log
- **Mac working copy: `~/ProjectSkullBreakerV3`** (2026-12-10). Clone of
  the GitHub repo; other machines stay in sync via `git pull` / `git push`.
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  `docs/PRIOR_VERSIONS.md` is reference only.
- **TFT + microSD + all 3 NRF24L01 radios share one physical SPI bus**
  with per-device CS (and CE for radios). Never assert two CS lines at once.
- **SD CS moved GPIO48 → GPIO9** (2026-12-10) because GPIO48 is the
  onboard NeoPixel. I2C SCL moved GPIO9 → GPIO18 to free it (I2C not
  wired yet). `include/pins.h` is authoritative.

## Next step (concrete)
1. Review V2 radio graphs and the ESP32-DIV visual reference. Then refine
   the modern layouts, update the fonts, retire Classic V2, and center
   the animated splash and its transition to the stationary logo.
2. User hand-tests the knob (one row per click, direction) and BOOT = back.
   If off, read the serial `knob:` lines and adjust `ENC_COUNTS_PER_STEP`
   / `ENC_DIRECTION` in `src/main.cpp`.
3. Then, as the user decides: wire the NRF24L01 radios (one per commit,
   shared SPI bus, check bulk capacitor needs for PA/LNA modules), or
   build real screens behind the module placeholders.
4. Confirm the exact rotary encoder model.

## Open questions / needs a human decision
- User said "the screen is inverted" (2026-12-10). ips was flipped to
  false; unconfirmed whether that fixed it or they meant upside down.
  Both are now toggles in Settings → Display.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. Do not assume you
know the plan from a chat transcript you can't see.
