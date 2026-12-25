# TerraControl

*Smart terrarium control for those who don't want their setup
to stop working the day some company decides to shut down their
servers — and for those who need more than one or two plugs.
A work in progress measured in years, not sprints, with a parts budget that long surpassed the
price of the off-the-shelf box, not counting the ones that
released their magic smoke. And if this accidentally turns out
to be a solid foundation for a home automation system — well,
that was definitely not the plan.*

![Illustration: terrarium with sensors, lamp and pump on smart plugs, and a water tank on a scale](hardware/TerraControl_System_Overview.png)

## In Short

TerraControl measures conditions inside a terrarium — temperature, humidity, soil moisture — and switches lighting, heating and irrigation accordingly. Everything runs locally on a small ESP32 microcontroller: no cloud account, no app subscription, no dependency on the home router.

Because animals depend on it, the system is built around one principle: **when something fails, it fails safe.** A broken sensor never triggers the heating, and if the controller itself stops working, every switched device turns itself off after a set time.

*For an overview, read on to [Project Status](#project-status). After that it gets technical.*

## Why I Built This

I keep animals that depend on the right temperature, light and humidity. The controllers I used had one outlet for a timer and one for temperature. Everything else ended up on a power strip, an extension cord and another power strip, and the cables decided where things could go. Setting them up was tedious, and they knew only temperature: no soil moisture, no water level.

One of them kept its time with a battery that was sealed in. When it ran empty, I had to drill it out, holder included, to replace it.

What bothered me most: I found nothing that would warn me when something went wrong, and no way to look inside. I had to trust a closed box with living animals. I have not tried every system on the market, so this is my experience, not a verdict.

The way out was a smart plug: Shelly plugs can be switched over plain HTTP, without any cloud. They also spare me from working on 230 V, which building with bare relays would have meant. That is how the project came to rely on Wi-Fi.

The price for that: with a wired relay, switching is one line, `digitalWrite(PIN, HIGH)`. Here, the part that talks to the plugs and switches them reliably takes about 2,100 lines of code.

Wi-Fi solves the cable problem, but it fails. That became the question behind this project: **how do you make up for an unreliable connection so well that you can trust it with animals?**

What came out of it:

| What I missed | What TerraControl does |
|---|---|
| Free choice of where things go | Up to ten smart plugs and sensor nodes, connected by Wi-Fi |
| More than temperature | Any measurement can switch a plug: humidity, soil moisture, water level *(sensor nodes: in progress)* |
| Safety when something fails | Every plug turns itself off if the controller stops renewing the command |
| A warning when something goes wrong | Firmly planned: monitoring that notifies the user |
| A look inside | Open source, with the reasoning behind every decision |

It was not the cheaper way: the parts have cost more than the box I could have bought, but they are far more flexible and capable.

It started as an idea for my tutoring students. It has long outgrown that, and became my way of learning how to build software together with an AI without giving up the decisions.

## How It Works

```mermaid
flowchart LR
    subgraph Terrarium
        S1[DHT22<br/>temperature + humidity]
        S2[Soil moisture]
    end
    subgraph MainUnit["MainUnit (ESP32)"]
        C[Controller<br/>daily schedules, decides]
        T[Clock<br/>RTC + NTP]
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
    T -- time --> C
    C -- desired state --> W
    W <--> P1
    W <--> P2
    N -- measurements --> W
    U -- "via home network" --> R
    R -- "web GUI" --> A
    R -- "time sync (NTP)" --> T
    U -. "without router:<br/>via access point" .-> A
```

*The diagram shows the target architecture — see [Project Status](#project-status) for what runs today.*

An ESP32 sits at the heart of the system as the **MainUnit**. It runs its own Wi-Fi access point, and the Shelly smart plugs and remote sensor nodes connect directly to it — not to the home router. All device communication stays local. If the router goes down, the terrarium keeps running.

Through the home router, the MainUnit gets the current time (NTP), and the web GUI for setting up the control will be reachable from the home network. A battery-backed clock (RTC) keeps the time when the router or the power is gone. Without a router, the user will connect directly to the MainUnit's access point and set the time by hand.

Sensors are wired to the MainUnit or, for spots further away, to an ESP32-C3 sensor node that reports over the access point. Once per second, the controller decides for every plug whether it should be on or off. The network worker then makes the plugs match that decision.

**The daily schedule:** every relay has its own. An entry applies from its start time until the next one begins and says *on*, *off* or *on demand*. On demand means a measurement decides: heating, for example, goes on below 28 °C and off at 30 °C. The upper value can differ per entry, so day and night get their own temperature. Minimum on and off times protect lamps and pumps from rapid switching.

**The failsafe:** every "on" command carries a timer. The plug switches itself off when the timer runs out, unless the MainUnit renews the command in time. The MainUnit only renews it while the controller keeps making valid decisions. A crashed controller or a lost Wi-Fi connection ends the same way: the plug turns off. So does a dead sensor, if the plug is switched on demand; fixed on and off times do not need a sensor and keep running.

## Project Status

> **🚧 The core is running, the user interface is next.** TerraControl switches smart plugs by daily schedules and measurements, tested on real hardware. It cannot be set up without programming yet.

| | |
|---|---|
| **Works** *(hardware-tested 2026-12-25 with three Shelly Plug S Gen3)* | Daily schedule per plug, switching by local sensors, failsafe, plugs that disappear and come back, clock without internet |
| **Built, not usable yet** | Adding and removing plugs, editing schedules, changing settings: the functions exist, the user interface is missing |
| **Next** | REST API and web GUI |
| **Firmly planned** | Notification when something goes wrong |

**Two earlier steps are already in use:**
- **The original prototype** *(separate codebase)* has been running a terrarium rack for over a year with a wired relay box. It exposed two failures that shaped this redesign: an unreliable SD card reader, and temperature sensors that report a plausible 0.0 °C after losing power.
- **A remote sensor node** *([separate repo](https://github.com/lernenrocks/ESP32-C3_RemoteSensor))* weighs the irrigation system's water tank and measures temperature and humidity. Its web GUI is the model for the one of the MainUnit.

## Design Decisions

The interesting part of this project is less *what* it does and more *why* it is built this way. A selection:

- **Own access point instead of the home network.** The plugs live in an isolated network that only the MainUnit controls. No cloud, no exposure to the home network, no dependency on the router.
- **Devices are identified by MAC address, not IP.** The MAC is built into the device, IP addresses change. Right before every request, the MainUnit looks up the device's current IP by its MAC in the access point's client list — nothing is cached. Each plug also has its own password (checked with Digest Auth, which never sends the password itself), so a different device on the same address refuses the request instead of being switched by mistake.
- **Desired vs. reported state instead of a command queue.** The controller only states what it *wants* ("heating on"). The network worker compares that with what the plug *reports* and sends a command only if they differ. There are no queued commands that could pile up or arrive late. Large platforms work the same way: AWS IoT keeps a desired and a reported state for every device ("device shadow"), openHAB separates command and state.
- **No decision without a valid measurement.** A sensor that fails often still delivers a plausible-looking value. The prototype showed it: a DHT22 that loses its power supply keeps running parasitically over its data line, sends all-zero bytes with a valid checksum, and reports 0.0 °C — which would turn the heating on. Each sensor class checks its own failure patterns. When a value is invalid, the controller makes no decision and the failsafe takes over.
- **Web GUI instead of a touch display.** The first plan was a touch display on the device. The web GUI of the sensor node turned out to be flexible enough, so the display was removed again: less hardware, less wiring, and every phone can operate it.
- **Built to run for months.** Microcontrollers have little memory, and repeatedly allocating and freeing memory at runtime slowly fragments it until the device crashes — typically after weeks. TerraControl allocates memory only on rare user actions (adding a device, changing a schedule); recurring code paths use fixed buffers only.
- **Device and entity are separate.** A physical device (e.g. a power strip, with one set of credentials) can hold several entities (four relays, power meters, a temperature sensor). Home Assistant and Zigbee2MQTT use the same split. So a device is polled once, not once per socket.
- **Every value has exactly one writer.** The user sets the mode, the controller sets the desired state, the network worker records what the device reports. No two tasks ever write the same value, which makes the concurrency between tasks traceable.
- **Credentials are wiped from memory after use.** Passwords are read into a buffer right before use and overwritten right after, in a way the compiler cannot optimize away. This way they cannot show up in a crash dump.
- **Time is passed in, not fetched.** Decisions receive the current time as a parameter instead of reading the clock themselves. This keeps them testable without hardware, including the timer overflow after 49 days.

The full reasoning, including rejected alternatives and the date each decision was made, lives in [`CLAUDE.md`](CLAUDE.md) (German).

## Architecture

| Task | Core | Role |
|---|---|---|
| Controller + sensors + clock (Arduino loop) | 1 | Reads sensors, applies the daily schedules, writes the desired state per relay, keeps the time |
| Network worker | 0 | Only place that talks to devices: switching, status polling, failsafe renewal |
| API worker *(planned)* | 0 | Web GUI and REST API, on both the access point and the home network |

| Module | Purpose |
|---|---|
| `Controller` | Decides per relay, once per second |
| `DailySchedule` / `EntryList` | The switching rule of one relay for 24 hours |
| `ApDeviceRegistry` / `ApDevice` | Physical devices on the access point: identity, credentials, polling schedule |
| `EntityBase` → `ApDeviceRelayBase` → `ShellyGen2Relay` | Switchable outputs, manufacturer-specific part kept thin |
| `ApDeviceSensor` | Any measurement reported by a device (power, energy, temperature, …) |
| `SensorManager` / `SensorBase` | Locally wired sensors (DHT22, soil moisture), fixed table per hardware variant |
| `NetworkWorker` / `WiFiManager` | Traffic to the devices; access point and connection to the home router |
| `DigestAuth` / `HttpClient` | SHA-256 Digest Auth over a plain `WiFiClient`, no heap |
| `NvsStorage` | Persistent settings, mirrored in RAM |
| `System` / `Clock` | Settings of the MainUnit itself; time from RTC and NTP |

Source layout - one folder per module, header next to its source file:

| Folder | Contents |
|---|---|
| `src/control/` | Controller and daily schedules |
| `src/devices/` | Device/entity layer for everything on the access point (Shellys, later C3 nodes) |
| `src/sensors/` | Locally wired sensors |
| `src/network/` | Network worker, WiFi, HTTP client, Digest Auth |
| `src/storage/` | NVS access |
| `src/system/` | MainUnit settings, clock |
| `src/common/` | Building blocks without dependencies on other modules: logging, MAC/IP helpers, credential hygiene, hardware variant |
| `include/` | Local configuration and factory defaults (`wifi_config.h` is not in the repository) |

Includes name the module (`#include "devices/ApDevice.h"`), so every file shows at the top which modules it depends on.

**Code documentation:** the headers are commented for [Doxygen](https://www.doxygen.nl/). Run `doxygen` in the project folder and open `docs/doxygen/html/index.html`.

## Roadmap

- [x] Shelly Gen2/3 control with SHA-256 Digest Auth *(rebuilt on the device layer, hardware-tested)*
- [x] Soft-AP — plugs connect directly to the ESP32, isolated from the home network
- [x] `SensorBase` — DHT22 temperature/humidity and soil moisture on a shared, NVS-backed abstraction
- [x] Device/entity layer — `ApDevice`, relays, measurement entities, registry with lock, Shelly Plug S Gen3 template
- [x] Persistent storage — NVS with RAM mirrors, custom partition table
- [x] Network worker + controller — desired/reported state reconciliation, failsafe renewal *(hardware-tested)*
- [x] Native unit tests for the device layer, due logic, schedules and controller (fake NVS, no hardware needed)
- [ ] Remote sensors — ESP32-C3 nodes outside the terrarium, polled on demand *(node firmware runs as a [prototype](https://github.com/lernenrocks/ESP32-C3_RemoteSensor); MainUnit side pending)*
- [x] Clock — RTC (DS3231) and NTP, correct time without internet
- [x] Daily schedules — fixed times or threshold with hysteresis, minimum on/off times *(hardware-tested)*
- [ ] **REST API + web GUI** ← *next*
- [ ] JSON config export/import
- [ ] NOR flash logging
- [ ] Onboarding wizard — add a factory-reset Shelly without touching its app
- [ ] **Monitoring** — detect relays that don't follow, notify the user
- [ ] Own power consumption (INA219)
- [ ] Flash encryption
- [ ] Local SNTP server — lets the plugs dim their LEDs at night

## Hardware

The MainUnit is headless: no display, no SD card. A web GUI — already proven on the remote sensor node — will be the only interface.

### MainUnit v1

| Component | Description | Quantity |
|---|---|---|
| ESP32 DevKit V1 | ESP32-WROOM-32D, 38-pin | 1 |
| Shelly Plug S | Smart Wi-Fi power plug, Gen2/3 | up to 10 (shared with remote sensor nodes) |
| DHT22 | Temperature and humidity sensor | up to 4 |
| Soil Moisture Sensor V1.2 | Capacitive, corrosion-resistant | 1 |
| DS3231 | I²C real-time clock with battery backup (CR2032 — at 3.3 V the module does not charge a rechargeable LIR2032) | 1 |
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

> In its current state, TerraControl is a development build. A fresh clone builds, starts the access point and logs the local sensors to the serial console. **Plugs cannot be added yet without writing code**: the function exists (`ApDeviceRegistry::create()`), but its user interface comes with the REST API and the onboarding wizard.

### Prerequisites
- [VS Code](https://code.visualstudio.com/) with the [PlatformIO](https://platformio.org/) extension
- ESP32 DevKit V1 (ESP32-WROOM-32D) and the hardware described above

### Build and flash

1. Clone the repository
   ```bash
   git clone https://github.com/lernenrocks/TerraControl.git
   ```
2. Optional: change name and password of the access point in `include/InitalCredentials.h`. They are written to the flash on the first start only.
3. Erase the flash once — the project uses its own partition table
   ```bash
   pio run -t erase
   ```
4. Build, flash and open the serial monitor
   ```bash
   pio run -t upload -t monitor
   ```

### Connect to the home router (optional)

Needed for NTP. The credentials are stored once with a special build:

1. Copy the template and fill in `WIFI_SSID` and `WIFI_PW`
   ```bash
   cp include/wifi_config.h.example include/wifi_config.h
   ```
2. Enable `-D ONE_TIME_SETUP` in `platformio.ini` and flash. This also stores a soil moisture calibration and a test schedule, see `src/OneTimeSetup.cpp`.
3. Disable the switch and flash again.

### Libraries
Installed automatically by PlatformIO:
- `adafruit/RTClib`
- `adafruit/DHT sensor library`
- `bblanchon/ArduinoJson` (v6)

## Testing

- **Unit tests** run on the PC with GoogleTest, no hardware needed: `pio test -e native` (194 tests: device layer, switching logic incl. `millis()` overflow, daily schedules, controller, MAC/HTTP helpers). The real source files run unchanged against fakes for Arduino, FreeRTOS and the NVS.
- **Integration tests** run manually on real Shelly plugs, see [checklist and results](docs/integrationstests.md). A timed relay test sequence can be compiled in with `-D HW_TEST_SEQUENCE` (see `platformio.ini`).

## How This Project Is Developed

Decisions are written down before they are built: what was decided, when, why, and which alternatives were rejected. When facts change, decisions get revisited — and the old reasoning stays visible. Recurring mistakes are collected in [`learnings/`](learnings/) (German), so they can be recognized in the next project.

[Claude Code](https://claude.ai/code) (Anthropic) serves as a sparring partner: researching documented approaches in other projects, challenging architecture decisions, playing through failure scenarios, and reviewing code. The core classes I write myself, with Claude reviewing them. Claude implements smaller, clearly specified changes — refactorings, cleanups, tests — and drafts documentation and code comments, after I've approved the approach. The decisions are mine.

## Feedback
Questions and feedback are always welcome — feel free to open an issue.
Please note that this is a hobby project and response times may vary.

## Author
Andy / lernenrocks<br>
[www.lernen.rocks](https://lernen.rocks/)

## License
[MIT](LICENSE)
