# V3 radio wiring

Check the model and pin 1 marking against the [Ebyte E01-2G4M27D drawing and pin table](https://www.ebyte.com/Uploadfiles/Files/2019-4-19/201941917633515.pdf#page=5).
Use the signal names if your module differs. The table uses ESP32-S3 GPIO numbers.

| Module pin | Radio 1 | Radio 2 | Radio 3 |
| --- | --- | --- | --- |
| 1 GND | GND | GND | GND |
| 2 VCC | 3.3 V | 3.3 V | 3.3 V |
| 3 CE | 4 | 6 | 15 |
| 4 CSN | 5 | 7 | 16 |
| 5 SCK | 40 | 40 | 40 |
| 6 MOSI | 41 | 41 | 41 |
| 7 MISO | 42 | 42 | 42 |
| 8 IRQ | unused | unused | unused |

1. Disconnect battery, charger, USB and regulator power before wiring.
2. Start with radio 1. Keep SPI wires short. The display and SD card
   stay on SPI2 (SCK 12, MOSI 11, MISO 13). All three radios share SPI3
   (SCK 40, MOSI 41, MISO 42). Remove any old radio connections to
   GPIO12/11/13 before connecting SPI3. Keep CE and CSN separate.
3. Use a regulated 3.3 V supply with a common ground. Verify polarity
   and rail voltage before connecting VCC. Never parallel regulator
   outputs or feed external 3.3 V into a USB-powered dev board.
   If using a separate radio regulator, run its output to the radios only.
   The Ebyte manual lists 490 mA per module during transmission at 3.3 V
   and recommends over 30% supply margin. For all three that implies
   roughly 2 A available for radios alone. The boot check does not transmit.
4. Boot and check for NRF24 #1 detected along with a working TFT and SD.
   Power off before adding each subsequent radio. A missing radio reports
   NC. The boot probe verifies SPI register access only. It cannot verify
   CE wiring, antenna operation or sustained supply capacity.

## Settings → Radios

The three external modules share SPI3. Opening this page checks each
module's register readback independently. A failed 4 MHz check retries at 1 MHz. A 1 MHz label identifies a slower pass. Online means the module replied
to both test values. Offline means the check failed. Bus error means SPI3
did not initialize, so no register checks ran.

The ESP32-S3 WiFi and Bluetooth LE rows show the last controller checks
from boot or a manual recheck. Idle means the check passed and the
controller is now off. Active means the controller is running. These
checks do not establish network connectivity or test antenna performance.

Press the knob to repeat all five checks. BOOT returns to Settings.

## 2.4 GHz receivers

Open **2.4 GHz → Receivers**. Each view checks SPI3 again and uses the
modules that answer. The radio configuration is receive-only with automatic
acknowledgement disabled. Leaving a view lowers CE and powers down the
receiver chips. This does not disconnect the module power rail.

- **Spectrum scanner** sweeps channels 0 through 125 (2400–2525 MHz).
  Turn to inspect a channel and press for a larger waterfall. The newest
  sample is at the top. The WiFi/BLE thermal renderer interpolates
  128 history rows. Colors saturate at 25% hits and fade with time. The
  numerical counts stay independent of this visual scaling.
- **Noise analyzer** plots the band mean and the busiest channel's hit
  rate over time, with the same waterfall below. Press to pause or resume.
- **Channel activity** groups readings by nearby frequency ranges. Turn
  between WiFi, BLE advertising and Zigbee. Press to pause or resume.
  Overlapping bands can all respond to the same signal.
- **Packet feed** captures real Enhanced ShockBurst (ESB) packets across
  channels 0–125 in one newest-first list. Hardware CRC is disabled and a
  2-byte sync lets each module lock onto the ESB preamble; every candidate
  is then validated against its own CRC-16 in software, so only genuine
  over-the-air packets appear (method from Bastille's nrf-research-firmware).
  Each sweep alternates 2 Mbps and 1 Mbps. A row shows the real 5-byte
  device address, channel, data rate and payload length; details add the
  packet id, the receiver set, the payload bytes and the copy count. Time
  is elapsed since entry or clear. Turn to browse, press for packet details,
  press again or use BOOT to return. Hold BOOT to clear live history.
  Hold the knob to open an SD packet log. See the import format below.
  This is receive-only: there is no transmit, inject or jam path.
- **Activity analyzer** sweeps all 126 channels and adds one row per
  frequency with a hit. Rows stay in discovery order. Turn to browse,
  press to toggle the live detail graph, or hold the knob to clear.
  The 72 most recent intervals (about 200 ms each) plot hit percentage.
  The list percentage covers every valid sample on that frequency since
  entry or clear. First and last seen are relative to now.
  A gap of at least 100 ms between hits starts another estimated burst.
  Last span measures first to last observed hit in that burst, not radio
  airtime. A single observation is marked Single hit. Receiver assignments
  rotate each sweep. Heard by lists only modules that registered a hit.
  No packet decoding, source tracking, or test transmitter is needed.

One hit means the NRF24L01+ received power detector tripped during a
sample. Percentages describe samples with hits. They cannot establish
signal strength in dBm, decode a protocol, or identify a device. See the
[Nordic specification, section 6.4](https://docs-be.nordicsemi.com/bundle/nRF24L01P_PS_v1.0/raw/resource/enus/nRF24L01P_PS_v1.0.pdf#page=25).
The [ESP32-DIV feature list](https://github.com/cifertech/ESP32-DIV)
and local V2 scanner and waterfall informed these views.
The Attacks menu uses only inert preview items.

## Packet log import

Use [the header-only CSV](packets.csv) as a template. Copy a log to
`/nrf24/captures/packets.csv`. Hold the knob in Packet feed to switch
between live and SD. Import pauses the receivers and keeps live history
separate. BOOT from the SD list also resumes live reception.

Supply the exact header, followed by unquoted, comma-separated ASCII
records in ascending elapsed time. Fields: `time_ms` 0–4294967295;
`address` exactly 10 hex digits (5 bytes, most significant first); `channel`
0–125; `rate` 1 or 2 (Mbps); `pid` 0–3; `length` 0–23 (payload bytes);
`receiver` 1–3; `payload` exactly `length`×2 hex digits (empty when length
is 0). Maximum file size is 64 KiB. Invalid files leave the live list intact.

Both views retain 128 unique records. Records matching address, channel,
rate, packet id, length and payload within 1000 ms of the first observation
share a row. Details include the receiver set and the number of additional
copies. Identical fields can merge distinct senders.
