# STATUS — read this first

> Every AI session updates this file before stopping. See `AGENTS.md` for
> the full protocol. This is the single source of truth for "what's going
> on right now" — more current than anyone's chat history.

**Last updated:** 2026-12-09
**Last updated by:** Claude (Sonnet 5), pushed to GitHub
**Project phase:** 🟡 Bootstrapping — no firmware code ported yet
**Repo:** https://github.com/Arxhsz/ProjectSkullBreakerV3 (private)

---

## ⚠️ In-progress / unstable
Nothing in progress. The project is freshly scaffolded and empty of code.

## Decision log
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  No code from the old trees (`OneDrive/Documents/ProjectSkullBreaker`,
  the `Downloads/Project-Skull-Breaker-V2-*` folders, etc.) will be copied
  in. `docs/PRIOR_VERSIONS.md` stays only as a reference for ideas, not a
  source to port from. Build everything in this repo from scratch going
  forward.

## What just happened
- Created `ProjectSkullBreakerV3/` as a clean folder (not a branch of the
  old v1/v2 trees found elsewhere on this machine).
- Set up the cross-AI handoff system: `AGENTS.md`, this file, `TASKS.md`,
  `CHANGELOG.md`, `.ai/state.json`.
- Initialized a local git repo (`git init`), no commits yet.
- No source code has been written or ported yet.

## Current state of the code
- `src/main.cpp` exists with a minimal, from-scratch sketch (serial boot
  message only — no radio/display/sensor code yet).
- `platformio.ini` targets `esp32-s3-devkitc-1` (Arduino framework).
  **Built and flashed successfully** to the real board on COM11
  (ESP32-S3, QFN56 rev v0.2, 8MB embedded PSRAM — matches the N16R8).
  Serial monitor confirmed the boot message prints. Build: RAM 6.6%,
  Flash 8.1% used.
- `include/pins.h` now holds the real, confirmed pin map (see Decision
  log below).
- `src/main.cpp` now initializes the display (Arduino_GFX, ST7796,
  shared-bus `Arduino_HWSPI` class), attempts SD card init on the same
  shared SPI bus, and attaches the rotary encoder (ESP32Encoder, A/B
  quadrature + button). Built and flashed to the real board
  successfully. On the last flash: display init reported OK, SD init
  FAILED (expected — only the screen is physically wired right now, no
  SD card/breakout connected yet), encoder attached in software but not
  yet physically wired to test real turns/presses.
- Backlight is now PWM-dimmable via `PIN_TFT_BL` (ESP32 LEDC peripheral,
  5kHz/8-bit) and wired to the encoder count as a live test — turning
  the encoder changes brightness 0-255 and prints it over Serial.
- **Encoder confirmed working on real hardware** (user physically wired
  it): clean ±1 per click after fixing a bug where brightness was
  computed as `count * 4` — a single click's contact-bounce burst could
  swing that past 0 and clamp straight to black. Now uses an incremental,
  clamped-step approach instead. Also fixed a PCNT driver error from
  calling `setFilter()` before the encoder's hardware unit existed.
- **SD card still not detecting.** Debugged further: user confirmed the
  display DOES physically render (saw "SD: FAIL" in red text on the real
  screen — display/bus wiring is good). User tried 3 different microSD
  cards, all known-good on a PC, all fail here. Then ran a full isolation
  test (`src/main.cpp` temporarily stripped to SD-only, no display/
  encoder code at all, committed as-is) — **still fails at both default
  and 400kHz speeds, fully isolated.** This rules out: bad cards, bus-
  sharing/contention with the display. Points to either a physical
  wiring/breadboard-contact fault or a power issue, or a dead breakout
  board. Not yet resolved — see TASKS.md for the physical checks to try
  next (none of which an AI session can perform remotely).
  ⚠️ **`src/main.cpp` currently holds the SD-ONLY isolation test, not the
  full display+SD+encoder+backlight firmware.** The full version is in
  git history (commit before this isolation test) — restore it with
  `git log --oneline` to find that commit, or `git show <hash>:src/main.cpp`,
  once the SD hardware issue is resolved. Don't build on top of the
  isolation-test file as if it were the real firmware.
- ⚠️ Screen visual confirmation still outstanding — asked the user
  twice whether colors/text actually appeared on the physical panel;
  no answer yet as of this entry. Software-level `gfx->begin()` returning
  true does NOT prove the panel is actually displaying anything (no
  MISO/readback wired from the panel) — only looking at it confirms that.

## Confirmed hardware (from user's AliExpress order history)
- ESP32-S3-N16R8 dev board
- 3.5" SPI TFT, **ST7789V/ST7796S driver family**, 320×480 @ 3.5"
  (listing bundles 2.4"–3.5" sizes under this driver name)
- MAX17048 battery fuel-gauge module (I2C/STEMMA QT) — came bundled in
  the same order as the TFT; this is a battery monitor, **not** the
  rotary encoder (easy to mix up from thumbnails — see chat history)
- 3x EByte E01-2G4M27D (NRF24L01+ PA/LNA, SPI)
- Adafruit 4682 microSD breakout (SPI)
- 2x TPS63802 buck-boost modules (power regulation only)
- Rotary encoder: user says they already have one; exact model not
  confirmed from order history yet. Pin map assumes a standard EC11-style
  mechanical encoder (A/B quadrature + push-button).

## Decision log
- **v3 starts fresh — not ported from v1/v2.** User decided 2026-12-09.
  No code from the old trees (`OneDrive/Documents/ProjectSkullBreaker`,
  the `Downloads/Project-Skull-Breaker-V2-*` folders, etc.) will be copied
  in. `docs/PRIOR_VERSIONS.md` stays only as a reference for ideas, not a
  source to port from. Build everything in this repo from scratch going
  forward.
- **TFT + microSD + all 3 NRF24L01 radios share one physical SPI bus**
  (SCK/MOSI/MISO), each with its own CS (and CE for the radios) pin. This
  is standard — SPI.beginTransaction() per device-library call handles
  differing clock speed/mode automatically; the rule is never assert two
  CS/CSN lines at once. Decided 2026-12-09, see `include/pins.h` header
  comment for the full reasoning.

## Next step (concrete)
1. Verify the skeleton actually builds (`pio run`) on a machine with
   PlatformIO installed — not yet done from this session.
2. Confirm the exact rotary encoder part (model/pinout) once known.
3. Start wiring real driver code against `include/pins.h`: display first
   (pick a library matching ST7789V/ST7796S — e.g. Adafruit_ST7796S_kbv
   or a configured TFT_eSPI), then the encoder, then SD, then the radios.
   One module per commit, noted in CHANGELOG.md each time.

## Open questions / needs a human decision
- Where should this folder ultimately live permanently (it currently sits
  in a temporary session workspace, but the GitHub repo is the durable
  backup regardless)? Not yet answered.
- ✅ Pushed to GitHub as a **private** repo:
  https://github.com/Arxhsz/ProjectSkullBreakerV3 — connect ChatGPT (or
  any other AI) to it via its GitHub/repo connector for live read access,
  instead of pasting files. It is private, so only accounts the owner
  grants access get to see it — don't make it public without asking.

## How to resume if you are a different AI than last time
Read `AGENTS.md`, then this file, then `.ai/state.json`. You have
everything you need. Do not assume you know the plan from a chat transcript
you can't see — this file is more current than that.
