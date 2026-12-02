# LoRaWAN Flame Detector

![ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3-E7352C?style=flat-square)
![C++](https://img.shields.io/badge/Firmware-C%2B%2B%20%2F%20Arduino-00599C?style=flat-square)
![LoRaWAN](https://img.shields.io/badge/LoRaWAN-EU868-0F7B6C?style=flat-square)
![TTN](https://img.shields.io/badge/Network-The%20Things%20Network-0D83D0?style=flat-square)
![Datacake](https://img.shields.io/badge/Dashboard-Datacake-1F2937?style=flat-square)
![KiCad](https://img.shields.io/badge/Schematic-KiCad%2010-314CB0?style=flat-square)

A flame detection node that sounds a local alarm the moment it sees a flame and reports it over **LoRaWAN** to The Things Network (TTN) and a live Datacake dashboard. No Wi-Fi, no SIM card and no gateway of its own: a 4-byte radio message to the public TTN gateways is all it needs.

Designed, built and tested by **Muhammad Ans** for the Sensors and Actuator Networks course at Rhine-Waal University of Applied Sciences (HSRW), Kleve, winter semester 2026/27.

**Live dashboard:** [Datacake – SAN Flame Detection System](https://app.datacake.de/dashboard/d/21a7bd7c-7594-4ac8-9182-86c93d98a672)  
**Technical documentation:** [PDF, 13 pages](docs/LoRaWAN_Flame_Detector_technical_documentation.pdf)  
**Presentation:** [PDF, 6 slides](docs/LoRaWAN_Flame_Detector_presentation.pdf)

<p align="center">
  <img src="docs/images/tile-breadboard.jpg" width="32%" alt="The prototype on the breadboard">
  <img src="docs/images/tile-ky026.jpg" width="32%" alt="KY-026 flame sensor module">
  <img src="docs/images/tile-wio.jpg" width="32%" alt="Wio-SX1262 LoRa radio">
</p>

## Highlights

- **End to end on real hardware:** flame → local buzzer within a second → LoRaWAN uplink → TTN → live dashboard. Verified on 30 November and again on 2 December 2026 with the buzzer sounding: the alarm and the clear reached TTN and Datacake 7 seconds apart.
- **Firmware in C++** on the ESP32-S3: windowed flame detection with a noise filter, a 5 s alarm hold, an alert queue that respects the EU868 1 % duty cycle, and a LoRaWAN session kept in flash so the node reconnects instantly after a power cycle.
- **Hardware:** BC547C low-side buzzer driver with boot-safe pull-down, KiCad schematic, measured supply rails and load current (25 mA).
- **Measured sensor response:** idle 413–427 counts vs. flame 103–135 counts, with the alarm threshold set at 250 in between.
- **Documented for reproduction:** wiring, payload format, TTN and Datacake setup, decoders and a 13-page technical report.

**Tech stack:** C++ (Arduino core for ESP32) · RadioLib · LoRaWAN 1.1 OTAA · The Things Stack (TTN eu1) · JavaScript payload decoders · Datacake webhooks · KiCad 10

## How it works

![Data path: KY-026 flame sensor, XIAO ESP32-S3, KY-012 buzzer, Wio-SX1262 radio, TTN, Datacake](docs/images/data-path.png)

1. A **KY-026** flame sensor sees the infrared light of a flame. Its analogue output drops when a flame is present.
2. A **Seeed XIAO ESP32-S3** samples that output every 20 ms and decides "flame" or "no flame".
3. The XIAO switches a **KY-012** buzzer through a BC547C transistor. The alarm sounds immediately and works even without a network.
4. A **Wio-SX1262** radio sends a 4-byte uplink on EU868 (OTAA join) the moment the alarm starts and again when it clears.
5. A public gateway passes it to **TTN**, which decodes the bytes.
6. A webhook forwards each message to **Datacake**, which shows the alarm state, the sensor reading and the buzzer state.

Only one hop is wireless: the LoRa message from the node to the gateway.

### Flame detection logic

The KY-026 analogue output is inverted: more flame means a **lower** ADC count. At idle the sensor reads about **400–420** counts. A flame in front of it pulls the reading down to about **60–135**, depending on its distance.

![Calibration: idle about 419 counts, flame about 122 counts, threshold 250](docs/images/calibration.png)

- A flame flickers, so the firmware looks at the **lowest reading in each 250 ms window**, not a single sample.
- A window counts as "flame" when at least **2 samples are at or below 250 counts**. One noisy sample cannot trigger the alarm.
- The alarm **holds for 5 s** after the last flame window. The buzzer gives a steady tone instead of chirping with the flicker, and it switches off on its own once the flame is gone.
- The buzzer output is driven LOW in the first line of `setup()`, and a 10 kΩ pull-down on the transistor base keeps it silent during boot.

### Uplink behaviour

| Event | What is sent |
|---|---|
| Alarm starts | Immediately, with the strongest (lowest) reading seen |
| Alarm clears | When the 5 s alarm hold has ended (on 2 Dec the clear reached TTN 7 s after the alarm) |
| No change | Heartbeat once per hour |

Short alarms are not dropped: if the radio has to wait for airtime, the alarm is queued and sent on the next possible uplink, followed by the clear.

The node sends at **DR5 (SF7, 125 kHz)** with ADR off. That is about 50 ms of airtime per message, which stays inside the EU868 1 % duty cycle and TTN's fair-use policy.

The LoRaWAN session is **stored in flash**. After a power cycle the node is back online immediately without a new join. The first uplink after a reset waits for the first complete 250 ms measurement window, so it always carries a real sensor reading.

### Payload (4 bytes, FPort 10)

| Byte | Content |
|---|---|
| 0–1 | `sensor_raw`: KY-026 ADC count, 16-bit big-endian, 0–4095 |
| 2 | `alert`: 1 = flame alarm active, 0 = clear |
| 3 | `buzzer_on`: 1 = buzzer sounding, 0 = silent |

Example: `00 12 01 01` = 18 counts, alarm active, buzzer on.

### Serial output

At 115200 baud the node prints one line per second: the average and the minimum reading of that second, the alarm and buzzer state, and how long until the next uplink is allowed.

![Serial Monitor while a flame is held in front of the sensor](docs/images/serial-alarm.png)

Bench test of the sensor, buzzer and radio together: the reading drops from about 400 to 89–217 counts while the flame is present, the buzzer switches on, and it switches off again as soon as the reading returns to about 400.

![Bench test: flame detected, buzzer on, radio ready](docs/images/serial-buzzer-test.png)

## Hardware

| Part | Role |
|---|---|
| Seeed XIAO ESP32-S3 + Wio-SX1262 kit | Microcontroller and LoRa radio, stacked on the board-to-board connector (no soldering) |
| KY-026 flame sensor (Joy-IT SensorKit X40) | Infrared flame detection, analogue output |
| KY-012 active buzzer | Local audible alarm, about 2.5 kHz |
| BC547C NPN transistor, 1 kΩ and 10 kΩ resistors | Low-side buzzer driver and base pull-down |
| 860–930 MHz antenna (Seeed A-03) | LoRa |
| Breadboard, jumper wires, USB-C cable | Wiring and power (5 V from USB) |

<p align="center">
  <img src="docs/images/tile-xiao.jpg" width="24%" alt="Seeed XIAO ESP32-S3">
  <img src="docs/images/tile-ky012.jpg" width="24%" alt="KY-012 active buzzer">
  <img src="docs/images/tile-antenna.jpg" width="24%" alt="860-930 MHz antenna">
  <img src="docs/images/tile-breadboard.jpg" width="24%" alt="Breadboard prototype">
</p>

### Wiring

![As-built wiring](docs/images/wiring.png)

| Function | XIAO pin | GPIO |
|---|---|---|
| KY-026 analogue output (AO) | D5 | 6 |
| Buzzer driver (via 1 kΩ to BC547C base) | D7 | 44 |
| KY-026 supply | 3V3 / GND | – |
| KY-012 `S` pin (buzzer +) | 5V (USB) | – |

The radio needs no wires: on the B2B connector it uses NSS 41, DIO1 39, RST 42, BUSY 40 and RF switch 38, with a 1.8 V TCXO. D8–D10 are used by the radio's SPI bus. Connect the **860–930 MHz** antenna to the Wio-SX1262, not the XIAO's 2.4 GHz connector.

**KY-012 pinout note.** The Joy-IT manual lists the KY-012 pins as signal, +V and GND. On our module the buzzer element sits directly between the pins marked `S` and `−`, and the middle pin is not needed. We therefore feed 5 V into `S` and switch `−` to ground through the BC547C. This arrangement was verified on the bench: 25 mA and a clear tone when switched on, 0 mA when off. Check your own module with a multimeter before wiring it, because KY-012 boards differ between suppliers.

The KiCad schematic is in [`hardware/kicad/`](hardware/kicad/).

### Buzzer driver measurements

| Measurement | Value |
|---|---|
| Buzzer current, sounding | 25 mA |
| Buzzer current, silent | 0 mA |
| Collector to GND, ON | 0.057 V |
| Collector to GND, OFF | 4.15 V |
| USB rail / 3.3 V rail | 5.00 V / 3.27 V |

## Software setup

1. Arduino IDE 2.x with the **esp32 by Espressif Systems** board package (tested with 4.0.0).
2. Library: **RadioLib 7.5.0**. Use exactly this version: 8.x changed `radio.begin()` and the sketch will not compile.
3. Board: `XIAO_ESP32S3`, USB CDC On Boot: Enabled, Erase All Flash Before Sketch Upload: Disabled (so the stored session and DevNonce counter survive a firmware update). Re-check the board after opening the sketch, because Arduino IDE sometimes falls back to "ESP32 Family Device".
4. Copy `firmware/flame_detector_lora/secrets.example.h` to `secrets.h` and fill in your DevEUI, AppKey and NwkKey. `secrets.h` is ignored by git.
5. Upload (close the Serial Monitor first), then open the Serial Monitor at 115200 baud.

Tuning values are at the top of the sketch:

| Constant | Default | Meaning |
|---|---|---|
| `kFlameTriggerCount` | 250 | A sample at or below this counts as flame |
| `kMinFlameSamples` | 2 | Flame samples needed in one 250 ms window |
| `kAlertHoldMs` | 5000 | Alarm hold time after the last flame window |
| `kEnableBuzzer` | true | Set to false for silent bench tests |
| `kDataRate` | 5 | EU868 data rate (5 = SF7) |
| `kForgetSavedSession` | false | Set true once to force a fresh join |

## The Things Network

1. Create an application on the **eu1** cluster and register an end device manually: **LoRaWAN 1.1.0**, **RP002 Regional Parameters 1.0.4**, Europe 863–870 MHz (SF9 for RX2), JoinEUI all zeros, DevEUI, AppKey and NwkKey generated by TTN.
2. Paste [`decoders/ttn_uplink_formatter.js`](decoders/ttn_uplink_formatter.js) under Payload formatters → Uplink → Custom JavaScript.
3. Power the node. It joins TTN on its own (OTAA) and saves its DevNonce counter and session in flash. Keep the antenna upright, connected to the Wio-SX1262 and near a window. For the first join, place the node where it has a good link to a gateway; the signal strength of each message is shown in the TTN live data.

![TTN live data: alarm uplink with 67 counts and the buzzer on, then the clear with 400 counts](docs/images/ttn-live-data-final.png)

## Datacake dashboard

1. Add a LoRaWAN device with network server **The Things Stack V3** and your DevEUI.
2. Create the fields `SENSOR_RAW` (Numeric), `ALERT` (Boolean) and `BUZZER_ON` (Boolean), and paste [`decoders/datacake_decoder.js`](decoders/datacake_decoder.js) as the payload decoder.
3. Create an API user that can record measurements, then add a **Datacake** webhook in TTN with that token.
4. Build the dashboard: a Boolean widget for the flame status ("Alert active" / "Clear"), a value widget for the raw reading and a Boolean widget for the buzzer.

![Datacake dashboard during a flame test (left) and after the flame was removed (right)](docs/images/dashboard-alert-clear.png)

## Design decisions

| Decision | Reason |
|---|---|
| LoRaWAN instead of Wi-Fi | Works without local network infrastructure, covers kilometres through public gateways, and needs only milliseconds of airtime per message. |
| Alarm decided on the node, not in the cloud | The buzzer must not depend on a network round trip of several seconds. The radio only reports what the node already decided. |
| Analogue output (AO) instead of the module's comparator (DO) | AO gives a measurable value, so the threshold can be calibrated in software and the reading can be shown on the dashboard. |
| Lowest reading per 250 ms window, 2 samples required | A flame flickers, so single samples miss it; requiring 2 samples rejects isolated noise spikes. |
| 5 s alarm hold | Gives a steady alarm instead of a chirping one and releases on its own when the flame is gone. |
| Low-side BC547C switch with 10 kΩ pull-down | The 5 V buzzer draws 25 mA, which the GPIO only controls; the pull-down keeps it silent while the ESP32 boots. |
| SF7 with ADR off | About 50 ms airtime per message, so state changes reach the dashboard within seconds while staying inside the 1 % duty cycle. |
| Alert queue | An alarm that happens while the radio waits for airtime is sent on the next possible uplink instead of being dropped. |
| OTAA, session stored in flash | Session keys are negotiated per join; after a reset the node reuses its session and is online immediately. |
| Keys in `secrets.h`, excluded from git | No credentials in the public repository. |
| RadioLib pinned to 7.5.0 | Version 8.x changed the `begin()` API; pinning keeps the build reproducible. |

## Results

The full chain from flame to dashboard was tested on **30 November** and again with the final firmware on **2 December 2026**.

**2 December 2026 (final firmware, buzzer enabled):**

- **10:57:22**, lighter in front of the sensor: the buzzer sounded at once and TTN received `alert: true, buzzer_on: true, sensor_raw: 67`.
- **10:57:29**, flame removed: TTN received `alert: false, buzzer_on: false, sensor_raw: 400`. Alarm and clear reached the dashboard 7 seconds apart.
- A second run showed **Alert active, 60 counts, buzzer On** on Datacake, then **Clear, 400 counts, buzzer Off**.
- After a power cycle the node printed `Session restored from flash - no join needed` and sent its first uplink without rejoining.
- Radio link at SF7: **RSSI −101 dBm, SNR +9.2 dB** on campus and **RSSI −110 dBm, SNR +8 dB** from a residential building. SF7 needs about −7.5 dB, which leaves more than 15 dB of margin in both places.

**30 November 2026:**

- **17:33:15**, flame in front of the sensor: TTN received `alert: true, sensor_raw: 18` and Datacake switched to **Alert active**.
- **17:33:38**, flame removed: TTN received `alert: false, sensor_raw: 419` and the dashboard returned to **Clear**.

**Sensor and alarm:**

- Calibration (29 Nov): idle **413–427** counts (mean 418.6), flame **103–135** counts (mean 122.3). That is a clear gap around the 250-count threshold.
- With a flame held in front of the sensor, the average reading dropped to about 150 counts and the buzzer sounded continuously. It stopped a few seconds after the flame was removed (5 s alarm hold). The buzzer draws 25 mA through the BC547C stage.

## Safety

This is an educational prototype, not a certified fire alarm. Test only with a small, supervised flame (for example a lighter), keep it away from the breadboard, wires and USB cable, and never use the node as a replacement for a real smoke or fire detector.

## Repository structure

```
firmware/flame_detector_lora/   Arduino sketch + secrets.example.h
decoders/                       TTN uplink formatter and Datacake decoder
hardware/kicad/                 KiCad 10 schematic
docs/                           Presentation, technical documentation (PDF) and images
```

## Next steps

- Longer detection range: compare the reading with a slowly adapting baseline, so a flame 20–30 cm away is also detected.
- A 3D-printed enclosure with a window for the sensor.
- Battery power with deep sleep between readings.
- A remote "mute" command through a LoRaWAN downlink.
