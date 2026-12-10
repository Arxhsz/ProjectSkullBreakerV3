# CHANGELOG

Dated, human-readable log of what changed and why. Append, don't rewrite
old entries. This is the project's long-term memory — more durable than
any single AI's context window.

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
