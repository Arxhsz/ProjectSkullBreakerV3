# TASKS

Open task list for Project Skull Breaker v3. Any AI or human can add/check
off items here. Keep it current — this is read alongside STATUS.md.

## Open
- [ ] Confirm whether the screen physically shows anything (colors/text) —
      asked the user, no answer yet
- [ ] SD card: fails fully isolated (no display code), at both speeds,
      with 3 different known-good cards. Cards and bus-sharing are ruled
      out. Physical checks still needed (human only, not AI-doable):
      (1) move breakout to a fresh breadboard location/new jumpers,
      (2) meter-check actual 3V voltage at the breakout while powered,
      (3) meter continuity-check each pin individually (CS/CLK/DI/DO/3V/GND),
      (4) if all that checks out, suspect a dead breakout board.
- [ ] Restore full display+SD+encoder+backlight firmware to
      `src/main.cpp` (currently holds the temporary SD-only isolation
      test) once the SD hardware issue above is resolved — see STATUS.md
- [ ] Confirm exact rotary encoder model (not found in order history yet)
- [ ] Pick a permanent home folder for this project locally (currently in
      a temporary session workspace — see note in README.md; the GitHub
      repo is the durable copy regardless)
- [ ] Wire the 3 NRF24L01 radios, one per commit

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
- [x] Add display init code, SD card init code, rotary encoder reading
      code; built and flashed to real hardware
- [x] Add PWM backlight dimming (LEDC), wired to encoder count as a test
- [x] Encoder physically wired and confirmed working on real hardware
