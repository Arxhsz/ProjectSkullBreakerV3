# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-10
**Last updated by:** Claude (Opus 5.5), pushed to GitHub
**Project phase:** 🟢 Core peripherals working on real hardware (display, SD, encoder, backlight, NeoPixel)
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## ⚠️ In-progress / unstable
- **Menu UI just added (2026-12-10), not yet tested by hand.** It builds,
  flashes and boots into the menu, but nobody has turned the knob through
  it yet. Unverified: knob direction (`ENC_DIRECTION` in main.cpp), one
  row per click (`ENC_COUNTS_PER_STEP`), long-press back.

## Menu UI (UI shell only — features are NOT implemented)
- User's direction: build the UI to *enter* features, not the features
  themselves. Every feature is a `Placeholder` item ("Not built yet").
- Engine: `include/ui.h` + `src/ui.cpp` (generic, menu stack, partial
  redraw on move, scroll arrows). Layout/labels: `src/menus.cpp` — edit
  only that file to add, rename or remove entries.
- Controls: turn = move, short press = open, hold 600 ms = back.
- Only working screen: Settings → Brightness (backlight + NeoPixel,
  min 8/255 so the screen never goes fully black). The knob no longer
  changes brightness directly.
- Current menu: Radios (Radio 1/2/3), SD Card (Browse Files, Card Info),
  Tools, Settings (Brightness, LED Color, About). Placeholder names —
  waiting on the user's real list.

## Current state of the firmware (`src/main.cpp`), all verified on hardware
- **Display**: ST7796 320x480 via Arduino_GFX `Arduino_HWSPI` (shared bus
  class, `is_shared_interface=true`). User confirmed text renders on the
  physical panel.
- **Backlight**: PWM dimming on `PIN_TFT_BL` (LEDC, 5 kHz, 8-bit).
- **Rotary encoder**: ESP32Encoder half-quad + push button. Each click
  steps brightness by 1 (clamped delta, debounced via PCNT filter).
- **Onboard NeoPixel** (GPIO48): dims together with the backlight off the
  same encoder value. Fixed white for now.
- **microSD**: mounts with the Arduino `SD` library on the shared bus
  (CS = GPIO9, 4 MHz with 1 MHz fallback). Shows type/size on screen,
  writes `/skullbreaker_test.txt` and reads it back. Verified 2026-12-10
  with an 8 GB SDHC card: mount OK, write/read PASS, root listing works.
  If mount fails, a raw CMD0 probe runs and its byte is shown on screen
  (0x01 = card answers, so it's a format problem; 0xFF = wiring problem).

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
1. Wire the NRF24L01 radios, one per commit, on the shared SPI bus
   (pins in `include/pins.h`). Check whether they need a bulk capacitor
   on their supply (PA/LNA modules draw current spikes).
2. Confirm the exact rotary encoder model.

## Open questions / needs a human decision
- Where should this folder live permanently on the user's machine? (It
  currently sits in a temporary session folder; GitHub is the durable copy.)
- NeoPixel color: fixed white for now — user may want something else.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. Do not assume you
know the plan from a chat transcript you can't see.
