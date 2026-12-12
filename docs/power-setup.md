# Battery power setup

The project pin map identifies a MAX17048 fuel gauge and two TPS63802
modules. The supplied TPS63802 listing names 3.3 V, 4.2 V and 5 V
options. The voltage of the specific module still needs confirmation.
The exact blue TP-series charger, module pinouts and cell charge rating
also need confirmation. The following connections assume
an Adafruit-style MAX17048 breakout and a charger with a documented
power-path system output.

## Fuel gauge

| Gauge connection | Connect to |
| --- | --- |
| SDA (sometimes SDI) | ESP32-S3 GPIO8 |
| SCL | ESP32-S3 GPIO18 |
| STEMMA QT power or VIN | ESP32-S3 3V3 logic rail |
| GND | System ground |
| Battery input (BAT/BAT+) | The same protected cell terminals used by the charger's BAT port, with verified polarity |

The gauge measures the cell directly and needs the cell connected to
respond. The module's two battery JST connectors are parallel. They
carry the cell voltage and provide no power-path isolation. Verify the
specific breakout's pin labels and JST polarity before connecting it.
[Adafruit pinout](https://learn.adafruit.com/adafruit-max17048-lipoly-liion-fuel-gauge-and-battery-monitor/pinouts)

### Soldered battery leads

On the pictured MAX17048 breakout, the two round pads just below the part
number are labeled **GND** (left) and **Bat** (right). With USB and the
battery disconnected, solder the positive lead to Bat and the negative
lead to GND. Check continuity to the corresponding battery JST pins and
verify there is no short between Bat and GND before plugging in the pack.
Solder to the breakout or a disconnected pigtail. Keep soldering heat away
from the cell itself. Keep the breakout's VIN on the 3.3 V logic rail.
[Adafruit pinout](https://learn.adafruit.com/adafruit-max17048-lipoly-liion-fuel-gauge-and-battery-monitor/pinouts)

## Charger and regulator

```text
USB input -> 1S charger with documented power path
                   BAT <--> protected cell
                                   |
                              MAX17048 BAT
                   SYS/LOAD -> TPS63802 VIN -> verified 3.3 V rail
```

- Match the charger's termination voltage and current to the battery
  label or datasheet. Size the charger and regulator for the expected
  load. The BQ24074 is an example of a charger with an independently
  managed system output. Confirm any board's outputs and limits from its
  schematic. [TI power-path reference](https://www.ti.com/product/BQ24074)
- Verify the regulator module's actual output is 3.3 V with a meter
  before connecting the ESP32-S3. The TPS63802 chip has an adjustable
  output. Use one regulator for the initial setup. Keep two regulator
  outputs separate unless their module documentation supports parallel
  operation. [TI regulator datasheet](https://www.ti.com/product/TPS63802)
- Disconnect the external 3.3 V source from the dev board for USB-powered
  flashing unless the exact board schematic provides and documents
  isolation. [Espressif power supply options](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html#power-supply-options)

## If the blue board is a TP4056 module

Confirm the model and board schematic first. A TP4056 chip is a
single-cell charger and terminates based on current at its BAT pin.
A load on that node can interfere with charge termination. Pads marked
OUT+ and OUT- alone do not establish load sharing. Some versions place
a protection switch between B- and OUT-. Keep those nodes separate
until the module wiring is known. Use a documented power-path charger
for running the project while it charges.
[Top Power TP4056 datasheet](https://www.toppwr.com/uploadfile/file/20240307/65e993d6379ea.pdf#page=2)

## Verification

First validate the regulated rail without the ESP32 attached. Then check
**Settings → Battery** for cell voltage and state of charge. The displayed
SOC trend is the gauge's estimate in percentage points per hour. Actual
charging state requires the charger's status signal and its board pinout.
[Gauge register description](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX17048-MAX17049.pdf#page=11)

## Charger USB input detection

GPIO39 uses an internal 3.3 V pull-up. Reserve it for an isolated
open-collector output that pulls low when charger USB power is present.
Use a 5 V input optocoupler module with built-in current limiting and
a separate, unpowered phototransistor output. Verify its data sheet.
Collector goes to GPIO39 and emitter to ESP32 GND. Only connect the
input side across confirmed 5 V USB VBUS and its return. The + and -
markings alone are ambiguous. Never connect 5 V directly to GPIO39.
Check the pad pair with the board documentation and meter first.
The ESP32 programming port is separate from this sensor.

Settings → Battery and serial F report the input. Undetected includes
a missing sensor. A stable transition triggers a wake notification
after two polls at least 100 ms apart. Allow extra time during sleep.
Verify both edges with charger USB unplugged and plugged in.
The signal reports input power only. Charging requires separate status
information. See the [ESP32-S3 electrical limits](https://documentation.espressif.com/esp32-s3_datasheet_en.pdf).
