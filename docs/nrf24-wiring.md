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
