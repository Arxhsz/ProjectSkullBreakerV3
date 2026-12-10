# TASKS

Open task list for Project Skull Breaker v3. Any AI or human can add/check
off items here. Keep it current — this is read alongside STATUS.md.

## Open
- [ ] Hand-test the menu UI with the knob (direction, one row per click, hold = back)
- [ ] Get the user's feature list and put those labels in `src/menus.cpp`
- [ ] Wire the 3 NRF24L01 radios, one per commit
- [ ] Confirm exact rotary encoder model
- [ ] Pick a permanent home folder for this project locally (GitHub repo
      is the durable copy regardless)
- [ ] Decide NeoPixel color (fixed white for now)

## Done
- [x] Create `ProjectSkullBreakerV3` folder
- [x] Set up cross-AI handoff system (AGENTS.md, STATUS.md, TASKS.md,
      CHANGELOG.md, .ai/state.json)
- [x] Push to GitHub as a private repo:
      https://github.com/Arxhsz/ProjectSkullBreakerV3
- [x] Decide fresh start (no port from v1/v2)
- [x] PlatformIO skeleton, `include/pins.h` from confirmed hardware
- [x] Display working on real hardware (user confirmed text on panel)
- [x] PWM backlight dimming via encoder
- [x] Encoder wired and working (fixed brightness-jump and PCNT filter bugs)
- [x] Onboard NeoPixel dims with the backlight
- [x] SD card working: root cause was MOSI on the D1 pad instead of SI.
      Mount, type/size, write/read test all pass (2026-12-10)
- [x] Menu UI shell (engine + editable layout + Brightness screen), boots on hardware
