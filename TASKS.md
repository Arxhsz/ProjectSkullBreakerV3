# TASKS

Open task list for Project Skull Breaker v3. Any AI or human can add/check
off items here. Keep it current — this is read alongside STATUS.md.

## Open
- [ ] User hand-test: one row per knob click, direction, BOOT = back
- [x] Wire the three NRF24L01 radios on SPI3 (user reported wiring complete)
- [ ] Confirm exact rotary encoder model
- [ ] User: bring a 2.4 GHz mouse/keyboard dongle near the board and confirm
      the nRF24 Packet feed fills with real grouped ESB packets + a
      Wireshark-openable saved capture (needs a live transmitter; no TX here)
- [ ] User: validate battery/charger specs + cell voltage by meter (GPIO39 is
      presence-only); measure sleep current
- [x] Expand firmware space: 16 MB partition table, 12 MB app (flash 94% -> 25%) (2026-12-12)
- [x] nRF24 Packet feed: real promiscuous ESB capture, grouping, details,
      address/vendor filter, SD save (CSV + Wireshark PCAP) (2026-12-12)
- [x] Redraw the WiFi/BLE/RF "Attacks" icon (clean fan + bolt) (2026-12-12)
- [x] WiFi: Packet capture app -> PCAP (Wireshark) + CSV to /wifi/captures (2026-12-13, verified on COM11)
- [x] 2.4 GHz: jammer detector (passive, nRF24 RPD broadband-energy) (2026-12-13, verified on COM11)
- [x] Bluetooth: BLE capture app -> reconstructed PCAP + CSV to /bluetooth/captures (2026-12-13, verified on COM11)
- [x] Radio handoff WiFi -> nRF24 -> BLE in one boot, no crash (2026-12-13)
- [ ] User: open a saved /wifi or /bluetooth capture_0001.pcap in Wireshark to confirm it dissects as expected
- [ ] Remaining compiler warnings to tidy: format-truncation in menus.cpp:144 and ui.cpp (568/639); saver.cpp enum-conditional + unused flipBoxes
- [x] Align the battery icon with its percentage in the status bar (2026-12-12)

- [x] WiFi passive sniffers (promiscuous): probe/beacon/station/deauth/
      packet/EAPOL/pwnagotchi/hidden/security/vendor (2026-12-10)
- [x] Group matching SSIDs and show their channels in Scan Networks and Beacons
- [x] Add Modern Compact as the third layout option
- [x] Add V2-style waterfall and channel shapes to WiFi diagnostics
- [x] Refresh firmware fonts and spacing, and retire Classic V2
- [x] Center the animated and stationary boot logo and add the title fade
- [ ] Check physical panel quality at 60 MHz while scrolling
- [ ] (attacks stay UI-only unless the user scopes an authorized lab build)

## Done
- [x] WiFi part 1: scanner, details, signal monitor, channel analyzer, CSV save (2026-12-10)
- [x] Permanent Mac folder: ~/ProjectSkullBreakerV3, linked to GitHub (2026-12-10)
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
- [x] UI redesign: AA fonts/icons, Modern List + Classic V2 layouts, 5 themes,
      saved settings, splash loop + boot screen from the real logo (2026-12-10)
- [x] NeoPixel follows the theme color
