# Project Skull Breaker V3

Arduino firmware for ESP32-S3-N16R8 (16 MB flash, 8 MB PSRAM).
Use only with equipment and networks you own or have permission to test.

## Handoff

Latest update (2026-12-23) - Fix deauth flood: sends on WIFI_IF_STA like v2 (sniffStart's WiFi.mode(WIFI_STA) was killing the AP interface), proper 802.11 seq control + duration, v2 burst pacing (10 pkt / 20 ms).

Open hardware checks include the encoder model, one row per detent, direction and BOOT as Back. Check local edits with `git status -sb` before working.

## Where to start

- Build from this folder with `pio run`. Board settings live in `platformio.ini` and wiring in `include/pins.h`. See `docs/power-setup.md` before powering or flashing.
- Input and sleep start in `src/main.cpp`. Menus, drawing, splash and screen savers live in `src/ui/`.
- Look in `src/core/` for storage and preferences, `src/hardware/battery.cpp` for the gauge and battery screen, and `src/apps/` for the file browser.
- Feature screens and helpers share folders under `src/wifi/`, `src/ble/` and `src/rf24/`. Public headers stay in `include/`.
- For artwork, start with `tools/gen_assets.py` and `include/gen/assets.h`.

## Keeping this short

Replace the latest update with `./scripts/checkpoint.ps1 "What changed and what remains"`. Keep details in commits. Use `git log -5 --oneline` for recent work. Earlier notes are available with `git show 546f411:STATUS.md` or `git show 546f411:.ai/WIP.md` when needed.
