# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-10
**Last updated by:** Claude (Opus 5.5), pushed to GitHub
**Project phase:** 🟢 Core peripherals + full UI shell working on real hardware
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## ⚠️ In-progress / unstable
- **UI redesign (2026-12-10) verified by device screenshots, not yet by
  the user's hands.** Unconfirmed by a human: knob = exactly one row per
  click (`ENC_COUNTS_PER_STEP = 2` in main.cpp; serial no longer logs
  counts), knob direction (`ENC_DIRECTION`), BOOT button as Back.

## UI (shell only — module features are NOT implemented)
- User's direction: build the UI to *enter* features, not the features.
  WiFi / Bluetooth / 2.4 GHz / Tools are `Placeholder` items.
- Screenshots of every screen: `docs/ui/` (captured from the real board).
- Controls: turn = move, knob press = select, **BOOT (GPIO0) = back**.
- Two layouts (Settings → Appearance → Layout): **Modern List** (rounded
  cards with icons + subtitles, filled accent highlight) and **Classic V2**
  (V2's 2-column tile home + icon/divider rows, scaled to 320x480, written
  fresh — no V2 code ported).
- Five themes (Settings → Appearance → Theme): Toxic Yellow #F5FF00,
  Toxic Green #39FF14, Cosmic Purple #B66CFF, Arctic Blue #00D9FF,
  Crimson Red #FF304F. Near-black background. The onboard NeoPixel
  shows the theme color.
- Theme, layout and brightness persist in NVS (`src/settings.cpp`,
  namespace `sb3`), written only when a value changes.
- Boot: splash → boot screen with "PROJECT SKULL BREAKER / V3" and REAL
  init results (PSRAM, display, SD, input, theme) → menu.
- Splash (user-approved style, revised 2026-12-10): skull fades in ONCE,
  crack grows ONCE, then 3 fixed signal bars per side light inner→outer
  and go dark, 3 cycles; final cycle leaves them lit. Skull never moves
  and never fades out. Bars never travel/overlap (user complaint). Whole
  boot composition is centred. Total ~3.3 s.
- Display: `ips=false` in main.cpp — with `ips=true` the user saw
  inverted colors. If colors ever look inverted again, flip that flag.

### Code map (UI)
- `src/menus.cpp` — menu content. Edit this to add/rename entries.
- `src/ui.cpp` / `include/ui.h` — screens, both layouts, input handling.
- `src/render.cpp` / `include/render.h` — PSRAM framebuffer, anti-aliased
  shapes/text, `flush()` pushes only changed pixels (16-row bands).
- `src/splash.cpp` — splash + boot screen.
- `tools/gen_assets.py` → `include/gen/assets.h` + `src/gen/assets.cpp`
  (logo from `assets/logo.png`, icons drawn in code, Inter + JetBrains
  Mono fonts, OFL). Re-run after changing assets. Never hand-edit gen/.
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
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  `docs/PRIOR_VERSIONS.md` is reference only.
- **TFT + microSD + all 3 NRF24L01 radios share one physical SPI bus**
  with per-device CS (and CE for radios). Never assert two CS lines at once.
- **SD CS moved GPIO48 → GPIO9** (2026-12-10) because GPIO48 is the
  onboard NeoPixel. I2C SCL moved GPIO9 → GPIO18 to free it (I2C not
  wired yet). `include/pins.h` is authoritative.

## Next step (concrete)
1. User hand-tests the knob (one row per click, direction) and BOOT = back.
   If off, read the serial `knob:` lines and adjust `ENC_COUNTS_PER_STEP`
   / `ENC_DIRECTION` in `src/main.cpp`.
2. Then, as the user decides: wire the NRF24L01 radios (one per commit,
   shared SPI bus, check bulk capacitor needs for PA/LNA modules), or
   build real screens behind the module placeholders.
3. Confirm the exact rotary encoder model.

## Open questions / needs a human decision
- Where should this folder live permanently on the user's machine? (It
  currently sits in a temporary session folder; GitHub is the durable copy.)

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. Do not assume you
know the plan from a chat transcript you can't see.
