# TerraControl

*Smart terrarium control for those who don't want their setup
to stop working the day some company decides to shut down their
servers — and for those who need more than one or two plugs.
A work in progress measured in years, not sprints, with a parts budget that long surpassed the
price of the off-the-shelf box, not counting the ones that
released their magic smoke. And if this accidentally turns out
to be a solid foundation for a home automation system — well,
that was definitely not the plan.*

## In Short

TerraControl measures conditions inside a terrarium — temperature, humidity, soil moisture — and switches lighting, heating and irrigation accordingly. Everything runs locally on a small ESP32 microcontroller: no cloud account, no app subscription, no dependency on the home router.

Because animals depend on it, the system is built around one principle: **when something fails, it fails safe.** A broken sensor never triggers the heating, and if the controller itself stops working, every switched device turns itself off after a set time.

## Project Status

> **🚧 Redesign, core is running.** The `main` branch switches Shelly plugs over the ESP32's own access point. Configuration is still hardcoded (no web GUI yet).

| | |
|---|---|
| **Works on `main`** *(hardware-tested 2026-11-29 with three Shelly Plug S Gen3)* | Network worker polls the plugs (status, power, energy, temperature) and switches them; failsafe renewal keeps a relay on only while decisions keep coming, otherwise it drops by itself; plugs that disappear and come back are handled; controller with manual modes (`AUTO`, `FORCED_ON`, `FORCED_OFF`); local sensors (4× DHT22, soil moisture); settings in flash (NVS) |
| **Proof of concept** | One hardcoded rule: a DHT22 switches a lamp (on below 28 °C, off above 30 °C) |
| **Test scaffolding, removed later** | Plugs are onboarded from `wifi_config.h` (no onboarding wizard yet); a timed relay test sequence can be compiled in for new relay types |
| **Next** | Configurable switching rules, REST API and web GUI |
| **Original prototype** *(separate codebase)* | Has been running a terrarium rack for over a year, switching a wired relay box. Long-term operation exposed two failures that shaped this redesign: an unreliable SD card reader (replaced by NOR flash) and DHT22 sensors that report a plausible 0.0 °C after losing power (now detected as invalid) |
| **Remote sensor node** *(prototype, [separate repo](https://github.com/lernenrocks/ESP32-C3_RemoteSensor))* | In use: an ESP32-C3 weighs the irrigation system's water tank (HX711 + load cell) and measures temperature and humidity (DHT22). Its web GUI runs on its own REST API — the same approach the MainUnit will use |

## How It Works

```mermaid
flowchart LR
    subgraph Terrarium
        S1[DHT22<br/>temperature + humidity]
        S2[Soil moisture]
    end
    subgraph MainUnit["MainUnit (ESP32)"]
        C[Controller<br/>decides]
        W[Network worker<br/>executes]
        A[API worker<br/>web GUI + REST]
    end
    subgraph AP["MainUnit's own Wi-Fi access point"]
        P1[Shelly plug<br/>heating]
        P2[Shelly plug<br/>lighting]
        N[ESP32-C3 sensor node<br/>water tank scale, DHT22]
    end
    U[Phone / laptop]
    R[Home router]
    S1 -- wired --> C
    S2 -- wired --> C
    C -- desired state --> W
    W <--> P1
    W <--> P2
    W <-- measurements --> N
    U -- "via home network" --> R
    R -- "web GUI" --> A
    R -- "time sync (NTP)" --> W
    U -. "without router:<br/>via access point" .-> A
```

*The diagram shows the target architecture — see [Project Status](#project-status) for what runs today.*

An ESP32 sits at the heart of the system as the **MainUnit**. It runs its own Wi-Fi access point, and the Shelly smart plugs and remote sensor nodes connect directly to it — not to the home router. All device communication stays local. If the router goes down, the terrarium keeps running.

Through the home router, the MainUnit gets the current time (NTP), and the web GUI for setting up the control is reachable from the home network. Without a router, the user connects directly to the MainUnit's access point and sets the time by hand.

Sensors are wired to the MainUnit or, for spots further away, to an ESP32-C3 sensor node that reports over the access point. The controller compares each measurement against its rule and decides whether a plug should be on or off. The network worker then makes the plugs match that decision.

**The failsafe:** every "on" command carries a timer. The plug switches itself off when the timer runs out, unless the MainUnit renews the command in time. The MainUnit only renews it while it has a fresh, valid measurement and the controller is still deciding. A crashed controller, a dead sensor or a lost Wi-Fi connection all end the same way: the plug turns off.

## Design Decisions

The interesting part of this project is less *what* it does and more *why* it is built this way. Some of these decisions are already in the code; the others are settled and are part of the network worker and controller rebuild. A selection:

- **Own access point instead of the home network.** The plugs live in an isolated network that only the MainUnit controls. No cloud, no exposure to the home network, no dependency on the router.
- **Devices are identified by MAC address, not IP.** IP addresses change. Right before every request, the MainUnit looks up the device's current IP by its MAC in the access point's client list — nothing is cached. Each plug also has its own generated password (Digest Auth), so a different device on the same address answers with 401 and is never switched by mistake.
- **Desired vs. reported state instead of a command queue.** The controller only states what it *wants* ("heating on"). The network worker compares that with what the plug *reports* and sends a command only if they differ. There are no queued commands that could pile up or arrive late. This is the same idea as device shadows in AWS IoT or openHAB's split of command and state.
- **No decision without a valid measurement.** A sensor that fails often still delivers a plausible-looking value. The prototype showed it: a DHT22 that loses its power supply keeps running parasitically over its data line, sends all-zero bytes with a valid checksum, and reports 0.0 °C — which would turn the heating on. Each sensor class checks its own failure patterns. When a value is invalid, the controller makes no decision and the failsafe takes over.
- **Built to run for months.** Microcontrollers have little memory, and repeatedly allocating and freeing memory at runtime slowly fragments it until the device crashes — typically after weeks. TerraControl allocates memory only on rare user actions (adding a device); recurring code paths use fixed buffers only.
- **Device and entity are separate.** A physical device (e.g. a power strip, with one set of credentials) holds several entities (four relays, power meters, a temperature sensor). Home Assistant and Zigbee2MQTT use the same split. A power strip is polled once, not once per socket.
- **Every value has exactly one writer.** The user sets the mode, the controller sets the desired state, the network worker records what the device reports. No two tasks ever write the same value, which makes the concurrency between tasks traceable.
- **Credentials are wiped from memory after use.** Passwords are read into a buffer right before use and overwritten right after, in a way the compiler cannot optimize away. This way they cannot show up in a crash dump.
- **Time is passed in, not fetched.** Decisions receive the current time as a parameter instead of reading the clock themselves. This keeps them testable without hardware, including the timer overflow after 49 days.

The full reasoning, including rejected alternatives and the date each decision was made, lives in [`CLAUDE.md`](CLAUDE.md) (German).

## Architecture

| Task | Core | Role |
|---|---|---|
| Controller + sensors (Arduino loop) | 1 | Reads sensors, applies rules, writes the desired state per relay |
| Network worker | 0 | Only place that talks to devices: switching, status polling, failsafe renewal |
| API worker *(planned)* | 0 | Web GUI and REST API, on both the access point and the home network |

| Module | Purpose |
|---|---|
| `ApDeviceRegistry` / `ApDevice` | Physical devices on the access point: identity, credentials, polling schedule |
| `EntityBase` → `ApDeviceRelayBase` → `ShellyGen2Relay` | Switchable outputs, manufacturer-specific part kept thin |
| `ApDeviceSensor` | Any measurement reported by a device (power, energy, temperature, …) |
| `SensorManager` / `SensorBase` | Locally wired sensors (DHT22, soil moisture) |
| `DigestAuth` / `HttpClient` | SHA-256 Digest Auth over a plain `WiFiClient`, no heap |
| `NvsStorage` | Persistent settings, mirrored in RAM |

Source layout - one folder per module, header next to its source file:

| Folder | Contents |
|---|---|
| `src/devices/` | Device/entity layer for everything on the access point (Shellys, later C3 nodes) |
| `src/sensors/` | Locally wired sensors |
| `src/network/` | Network worker, WiFi, HTTP client, Digest Auth |
| `src/storage/` | NVS access |
| `src/system/` | MainUnit settings, logging, credential hygiene |
| `include/` | Local configuration only (`wifi_config.h` is not in the repository) |

Includes name the module (`#include "devices/ApDevice.h"`), so every file shows at the top which modules it depends on.

## Roadmap

- [x] Shelly Gen2/3 control with SHA-256 Digest Auth *(rebuilt on the device layer, hardware-tested)*
- [x] Soft-AP — plugs connect directly to the ESP32, isolated from the home network
- [x] `SensorBase` — DHT22 temperature/humidity and soil moisture on a shared, NVS-backed abstraction
- [x] Device/entity layer — `ApDevice`, relays, measurement entities, registry with lock, Shelly Plug S Gen3 template
- [x] Persistent storage — NVS with RAM mirrors, custom partition table
- [x] Network worker + controller — desired/reported state reconciliation, failsafe renewal *(hardware-tested)*
- [x] Native unit tests for the device layer, due logic and controller (fake NVS, no hardware needed)
- [ ] Remote sensors — ESP32-C3 nodes outside the terrarium, polled on demand *(node firmware runs as a [prototype](https://github.com/lernenrocks/ESP32-C3_RemoteSensor); MainUnit side pending)*
- [ ] RTC (DS3231) + local SNTP server — correct time without internet
- [ ] **Switching rules** — threshold with hysteresis, timed runs *(one hardcoded rule as proof of concept)* ← *next*
- [ ] Web GUI + REST API
- [ ] JSON config export/import
- [ ] NOR flash logging
- [ ] Onboarding wizard — add a factory-reset Shelly without touching its app
- [ ] Monitoring — detect relays that don't follow, notify the user
- [ ] Own power consumption (INA219)
- [ ] Flash encryption

## Hardware

The MainUnit is headless: no display, no SD card. A web GUI — already proven on the remote sensor node — will be the only interface.

### MainUnit v1

| Component | Description | Quantity |
|---|---|---|
| ESP32 DevKit V1 | ESP32-WROOM-32D, 38-pin | 1 |
| Shelly Plug S | Smart Wi-Fi power plug, Gen2/3 | up to 10 (shared with remote sensor nodes) |
| DHT22 | Temperature and humidity sensor | up to 4 |
| Soil Moisture Sensor V1.2 | Capacitive, corrosion-resistant | 1 |
| DS3231 | I²C real-time clock with battery backup (LIR2032) | 1 |
| W25Q128 | SPI NOR flash, 16 MB, for logging | 1 or more |
| Breadboard | 830 holes | 2–3 |
| Dupont cables | Male-to-Male / Male-to-Female / Female-to-Female | assorted |
| USB cable | Micro-USB, for ESP32 power and flashing | 1 |
| USB power adapter | 5 V, min. 1 A | 1 |
| Coffee | Black, strong | ∞ |

### Planned

| Component | Purpose |
|---|---|
| ESP32-C3 Super Mini | Remote sensor node outside the terrarium, connected via Wi-Fi — prototype with HX711 + load cell and DHT22 in use, see [ESP32-C3_RemoteSensor](https://github.com/lernenrocks/ESP32-C3_RemoteSensor) |
| INA219 | Measures the system's own power consumption |

![TerraControl MainUnit v1](hardware/TerraControl_MainUnit_V1_bb.png)

*[Download full diagram (PDF)](hardware/TerraControl_MainUnit_V1_bb.pdf)*

> **Outdated** — the wiring diagram predates the headless redesign and still shows the display. It may contain errors.

## Getting Started

> In its current state, TerraControl is a development build: it switches the plugs listed in `wifi_config.h` and logs device status and sensor values to the serial console.

### Prerequisites
- [VS Code](https://code.visualstudio.com/) with the [PlatformIO](https://platformio.org/) extension
- ESP32 DevKit V1 (ESP32-WROOM-32D) and the hardware described above

### Build and flash

1. Clone the repository
   ```bash
   git clone https://github.com/lernenrocks/TerraControl.git
   ```
2. Copy the configuration template and fill in your credentials
   ```bash
   cp include/wifi_config.h.example include/wifi_config.h
   ```
3. Erase the flash once — the project uses its own partition table
   ```bash
   pio run -t erase
   ```
4. Build, flash and open the serial monitor
   ```bash
   pio run -t upload -t monitor
   ```

### Libraries
Installed automatically by PlatformIO:
- `northernwidget/DS3231`
- `adafruit/DHT sensor library`
- `bblanchon/ArduinoJson` (v6)

## Testing

- **Unit tests** run on the PC with GoogleTest, no hardware needed: `pio test -e native` (126 tests: device layer, switching logic incl. `millis()` overflow, controller, MAC/HTTP helpers). The real source files run unchanged against fakes for Arduino, FreeRTOS and the NVS.
- **Integration tests** run manually on real Shelly plugs, see [checklist and results](docs/integrationstests.md). A timed relay test sequence can be compiled in with `-D HW_TEST_SEQUENCE` (see `platformio.ini`).

## How This Project Is Developed

Decisions are written down before they are built: what was decided, when, why, and which alternatives were rejected. When facts change, decisions get revisited — and the old reasoning stays visible. Recurring mistakes are collected in [`learnings/`](learnings/) (German), so they can be recognized in the next project.

[Claude Code](https://claude.ai/code) (Anthropic) serves as a sparring partner: researching documented approaches in other projects, challenging architecture decisions, playing through failure scenarios, and reviewing code. The core classes I write myself, with Claude reviewing them. Claude implements smaller, clearly specified changes — refactorings, cleanups, tests — after I've approved the approach. The decisions are mine.

## Feedback
Questions and feedback are always welcome — feel free to open an issue.
Please note that this is a hobby project and response times may vary.

## Author
Andy / lernenrocks<br>
[www.lernen.rocks](https://lernen.rocks/)

## License
[MIT](LICENSE)
