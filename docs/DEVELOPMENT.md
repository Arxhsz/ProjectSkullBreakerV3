# Development notes

Internal handoff for working on the firmware. For user-facing docs see the
[field manual](https://arxhsz.github.io/ProjectSkullBreakerV3/) and `README.md`.

## Build

- Build from the repo root with `pio run`. Board settings live in
  `platformio.ini`; wiring in `include/pins.h`. Read `docs/power-setup.md`
  before powering or flashing.
- The large UI assets (`assets.cpp`) are generated into `.pio/` at build time by
  `tools/pio_assets.py` (needs Python + Pillow); they are not committed.

## Layout

- Input, power and sleep start in `src/main.cpp`. Menus, drawing, splash and
  screen savers are in `src/ui/`.
- `src/core/` holds storage and preferences; `src/hardware/` the battery gauge,
  radio checks and diagnostics; `src/apps/` the file browser and attack previews.
- Feature screens live under `src/wifi/`, `src/ble/` and `src/rf24/`. Public
  headers stay in `include/`.
- Artwork starts with `tools/gen_assets.py` and `include/gen/assets.h`.

## Conventions

- Check local edits with `git status -sb` before working — a second tool edits
  this tree concurrently.
- Keep testing to authorized equipment and networks.
- Open `README.md` and the field manual as the user-facing reference; keep deep
  change history in commits (`git log --oneline`).
