# Midea UART Climate for ESPHome

[![ESPHome](https://img.shields.io/badge/ESPHome-2026.11%2B-3f7fbf?logo=esphome)](https://esphome.io)
[![ESP-IDF](https://img.shields.io/badge/framework-ESP--IDF%20%2F%20Arduino-c04a8a?logo=espressif)](https://docs.espressif.com/projects/esp-idf/)
[![Midea](https://img.shields.io/badge/appliance-Midea%20UART%20dongle-00a0e9)](https://midea.com)
[![UART](https://img.shields.io/badge/link-UART%209600%208N1-555)](https://en.wikipedia.org/wiki/Universal_asynchronous_receiver-transmitter)
[![License](https://img.shields.io/badge/license-GPL--3.0-green)](LICENSE)

A standalone **ESPHome external component** that speaks native Midea protocol over UART.
Drop it into any ESPHome node and it overrides the built-in `midea` component with an
enhanced driver: dehumidifier/purifier switch, appliance status binary sensors, deep
diagnostic sensors, and the full set of `midea_ac.*` automations.

Built on the battle-tested [MideaUART](https://github.com/dudanov/MideaUART) protocol
library and the ESPHome core `midea` climate platform.

---

## Hardware topology

```
 ┌────────────┐   UART 9600 8N1   ┌──────────────────┐   proprietary   ┌─────────────┐
 │   ESP32    │  ◄──────────────► │  Midea dongle    │  ◄────────────► │  Midea AC   │
 │  (ESPHome) │   TX/RX + 5V/GND  │ IoT Uni Dongle   │    2-pin bus    │  (indoor    │
 └────────────┘                   │ SLWF-01pro etc.  │                 │   unit)     │
                                  └──────────────────┘                 └─────────────┘
```

> ⚡ The dongle bus runs at **5 V logic**. Level-shift the ESP32's 3.3 V TX line
> (a simple divider or a 3.3→5 V shifter) and tie grounds together.

---

## What's in this component

| Platform | Entities | Notes |
|---|---|---|
| `climate` | The AC itself | modes, presets, swing, custom fan modes/presets, `autoconf`, beeper, Fahrenheit, follow-me |
| `switch` | `purifier` | dehumidifier/purifier (ionizer) function on supported units |
| `binary_sensor` | `filter_alert`, `display`, `defrost` | `filter_alert` = AC-reported flag **or** local runtime tracking (see below); the rest are appliance status flags |
| `button` | `filter_reset` | resets the local filter runtime timer (press after cleaning/replacing the filter) |
| `sensor` | 11 diagnostic sensors | compressor frequency/target/current/voltage, indoor & outdoor coil temps, discharge pipe temp, indoor/outdoor fan speeds, target fan speed, indoor humidity |

### Local filter tracking

Most Midea indoor units do **not** report a real filter state, so this component tracks it locally:
while the AC is powered on, runtime hours accumulate (persisted to flash, survives reboots/OTAs) and
`filter_alert` turns on once `filter_alert_hours` is reached (default **720 h**, roughly 3 months at
8 h/day, configurable on the climate). Press the `filter_reset` button after cleaning or replacing
the filter to start over.

## Notable improvements in this fork

Beyond the stock `midea` platform, the sample config shows several practical additions:

### RGB status LED (WS2812 on GPIO05)

A single addressable LED wired to **GPIO05** shows the AC mode as a color at a glance:
cool = blue, heat = red, dry = green, fan-only = grey, heat/cool (auto) = magenta, and
**off when the AC is off**. While the **ionizer** is running the LED switches to a slow
pulse *in the same mode color*; when the ionizer turns off it returns to the solid mode
color. Benefit: the AC's operating state is visible from across the room without opening
Home Assistant.

### Follow Me over IR (hardware mod)

`midea_ac.follow_me` normally needs the remote's IR blaster. On a dongle setup you can
solder a wire from the dongle's **IO13 pin (GPIO13 in ESPHome)** to the **IR receiver
OUT pad ("Rec 1 OUT") on the AC's display board** (SLWF-01Pro-v2 dongle; verify the pad
on your board revision before soldering), and set `remote_transmitter: carrier_duty_percent: 100%`
(100% for a direct connection to the TSOP receiver output, 50% for a bare IR LED).
The sample wraps it in a watchdog script that pauses Follow Me if the room temperature
stops updating for 15 min, so a dead sensor can't keep stale values flowing to the AC.
Note: this logic is intentionally conservative and a bit involved, see the sample YAML.
Benefit: the AC regulates using the temperature at the room sensor instead of its own
internal (often wall-mounted) sensor.

### Display switch masking

Some units report the LED screen as ON while the AC is off (it is physically off). The
sample uses a template switch that masks that firmware bug: it reports OFF whenever the
climate mode is OFF and only sends `display_toggle` while the AC is running.

### Local filter tracking

See [Local filter tracking](#local-filter-tracking) above: runtime-based `filter_alert`
plus the `filter_reset` button.

### `midea_ac.*` actions

`power_on` · `power_off` · `power_toggle` · `beeper_on` · `beeper_off` ·
`display_toggle` · `swing_step` · `follow_me` — usable in any ESPHome automation.

---

## Quick start

```yaml
esphome:
  name: midea-ac

esp8266:                  # Arduino framework only (ESP8266 or ESP32 Arduino)
  board: esp12e

external_components:
  - source: github://SeveranExp/esphome-midea
    refresh: always
    components: [midea]

uart:
  id: ac_uart
  baud_rate: 9600
  tx_pin: GPIO12
  rx_pin: GPIO14

climate:
  - platform: midea
    id: ac
    name: "Living Room AC"
    autoconf: true        # discover capabilities automatically
    beeper: true
    period: 5s
    filter_alert_hours: 720  # local filter tracking, ~3 months at 8 h/day

switch:
  - platform: midea
    purifier:
      name: "Ionizer"

binary_sensor:
  - platform: midea
    midea_id: ac
    filter_alert:
      name: "Filter Alert"
    display:
      name: "Display"
    defrost:
      name: "Defrost"

sensor:
  - platform: midea
    midea_id: ac
    compressor_frequency:
      name: "Compressor Frequency"
    indoor_coil_temperature:
      name: "Indoor Coil Temperature"
    # ... see sample-midea-ac-configuration.yaml for the full list
```

Flash, and the node starts talking to the AC immediately. Full working example (ESP-12E,
mode-color RGB LED, ionizer pulse, Follow Me over IR with watchdog, masked display switch):
[`sample-midea-ac-configuration.yaml`](sample-midea-ac-configuration.yaml).

---

## Protocol cheat sheet

| Parameter | Value |
|---|---|
| Baud rate | **9600** |
| Frame | **8 data bits, no parity, 1 stop bit (8N1)** |
| Logic level | **5 V** on the dongle bus |
| Poll period | `period:` (default `1s`), `timeout:` default `2s`, `num_attempts:` default `3` |
| Autoconf | `autoconf: true` probes supported modes/presets/swing at boot |

---

## Credits

- Protocol library: [dudanov/MideaUART](https://github.com/dudanov/MideaUART) (MIT)
- Climate platform: ESPHome core `midea` component (GPL-3.0), © ESPHome contributors
- This packaging & extensions: Pedro Liberal ([@SeveranExp](https://github.com/SeveranExp))

## License

GPL-3.0, inherited from ESPHome core. See [LICENSE](LICENSE).
