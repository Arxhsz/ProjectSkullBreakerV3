# Project Skull Breaker V3

Arduino firmware for ESP32-S3-N16R8 (16 MB flash, 8 MB PSRAM).
Use only with equipment and networks you own or have permission to test.

## Handoff

Latest update (2026-12-13) - Consolidated the handoff. Firmware unchanged. The last firmware commit keeps the selected row stable when lists reorder.

Open hardware checks include the encoder model, one row per detent, direction and BOOT as Back. Check local edits with `git status -sb` before working.

## Where to start

- Build from this folder with `pio run`. Board settings live in `platformio.ini` and wiring in `include/pins.h`. See `docs/power-setup.md` before powering or flashing.
- Input and sleep start in `src/main.cpp`. Navigation and drawing live in `src/menus.cpp`, `src/ui.cpp` and `src/render.cpp`.
- For a screen, open its `src/app_*.cpp` and follow the relevant includes. Storage, battery and preferences use `storage.cpp`, `fuel_gauge.cpp` and `settings.cpp` under `src/`.
- For artwork, start with `tools/gen_assets.py` and `include/gen/assets.h`.

## Keeping this short

Replace the latest update with `./scripts/checkpoint.ps1 "What changed and what remains"`. Keep details in commits. Use `git log -5 --oneline` for recent work. Earlier notes are available with `git show 546f411:STATUS.md` or `git show 546f411:.ai/WIP.md` when needed.
