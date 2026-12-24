<div align="center">

<img src="assets/logo_waves.png" alt="Skull Breaker V3 logo" width="180">

# Skull Breaker V3

**A handheld ESP32-S3 multi-radio research device — Wi-Fi, Bluetooth LE and 2.4 GHz.**

[Field manual](https://arxhsz.github.io/ProjectSkullBreakerV3/) ·
[Build & flash](https://arxhsz.github.io/ProjectSkullBreakerV3/flash.html) ·
[Hardware](https://arxhsz.github.io/ProjectSkullBreakerV3/hardware.html) ·
[Releases](https://github.com/Arxhsz/ProjectSkullBreakerV3/releases)

</div>

---

> **For authorized use only.** Use this device only on equipment and networks you
> own or have explicit permission to test. Transmit features exist for authorized
> research and lab use. Respect privacy and your local radio regulations.

Skull Breaker V3 is the **breakout, stable release** of the project — the main
line. Earlier hardware (V1, V2) were beta steps toward it. V3 adds a larger
3.5″ display, three dedicated NRF24 radios on their own SPI bus, a battery fuel
gauge, and a built-in hardware self-test.

## Highlights

- **Three radio systems** — Wi-Fi and Bluetooth LE on the ESP32-S3, plus three
  NRF24L01+ PA/LNA radios for the 2.4 GHz band.
- **Sniffers and authorized transmit tools**, kept in clearly separate menus.
- **PCAP capture** for Wi-Fi and BLE, saved to microSD for Wireshark.
- **Built-in diagnostics** — self-test the screen, every radio and the battery.
- **One-knob interface** — a rotary encoder and the BOOT button run everything.
- **On-device updates** — flash new firmware from the SD card.

## Hardware

| | |
|---|---|
| MCU | ESP32-S3-N16R8 (16 MB flash, 8 MB PSRAM) |
| Display | 3.5″ ILI9488 SPI TFT, 320×480 |
| Radios | 3× NRF24L01+ PA/LNA (SPI3) + ESP32-S3 Wi-Fi/BLE |
| Power | MAX17048 fuel gauge, USB-present sensing |
| Storage | microSD (SPI2, shared with the display) |
| Control | EC11-style rotary encoder + BOOT button |

Full pinout and wiring: [hardware guide](https://arxhsz.github.io/ProjectSkullBreakerV3/hardware.html),
plus `docs/nrf24-wiring.md` and `docs/power-setup.md`.

## Modules

| Module | What it does |
|---|---|
| **Wi-Fi** | Scanners, probe/beacon/station sniffers, deauth detector, PCAP capture, EAPOL/PMKID, and authorized transmit tools. |
| **Bluetooth LE** | Advertisement analyzer, radar, nearby advertisers, capture, Find My tracker, and authorized advertising tools. |
| **2.4 GHz** | NRF24 spectrum, noise, channel activity, packet feed and jammer detection; authorized transmit previews. |
| **Tools** | USB Rubber Ducky (DuckyScript from SD) and a Find My beacon. |
| **Files** | microSD browser, capture folders and PCAP output. |
| **Diagnostics** | Self-test the screen, radios, Wi-Fi, BLE and the battery gauge. |

Each app is documented in the [field manual](https://arxhsz.github.io/ProjectSkullBreakerV3/).

## Build & flash

```sh
git clone https://github.com/Arxhsz/ProjectSkullBreakerV3.git
cd ProjectSkullBreakerV3
pio run                      # build (PlatformIO; needs Python + Pillow for assets)
pio run --target upload      # flash over USB
pio device monitor -b 115200 # watch the boot log
```

Board, flash layout and partitions are all set in `platformio.ini`; wiring in
`include/pins.h`. You can also update an already-flashed device from SD — see the
[build & flash guide](https://arxhsz.github.io/ProjectSkullBreakerV3/flash.html).

## Documentation

The full field manual is published with GitHub Pages from `docs/`:
**https://arxhsz.github.io/ProjectSkullBreakerV3/**

Development notes for working on the firmware live in
[`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md).

## Contributors

- **[Arxhsz](https://github.com/Arxhsz)** — creator and maintainer

## Legal & safety

This project is for electronics research, defensive diagnostics and controlled,
authorized testing. Transmitting on licensed bands, interfering with networks or
devices you don't own, or capturing others' communications may be illegal where
you live. You are responsible for using it lawfully.
