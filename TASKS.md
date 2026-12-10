# TASKS

Open task list for Project Skull Breaker v3. Any AI or human can add/check
off items here. Keep it current — this is read alongside STATUS.md.

## Open
- [ ] Confirm exact rotary encoder model (not found in order history yet)
- [ ] Pick a permanent home folder for this project locally (currently in
      a temporary session workspace — see note in README.md; the GitHub
      repo is the durable copy regardless)
- [ ] Wire display driver (ST7789V/ST7796S) against `include/pins.h`
- [ ] Wire rotary encoder reading (A/B quadrature + button)
- [ ] Wire SD card, then the 3 NRF24L01 radios, one per commit

## Done
- [x] Create `ProjectSkullBreakerV3` folder
- [x] Set up cross-AI handoff system (AGENTS.md, STATUS.md, TASKS.md,
      CHANGELOG.md, .ai/state.json)
- [x] `git init`
- [x] Push to GitHub as a private repo:
      https://github.com/Arxhsz/ProjectSkullBreakerV3
- [x] Decide fresh start (no port from v1/v2)
- [x] Add minimal PlatformIO skeleton (platformio.ini + src/main.cpp)
- [x] Confirm real hardware from order history, write `include/pins.h`
- [x] Build and flash skeleton to real ESP32-S3 board (COM11), verified boot
