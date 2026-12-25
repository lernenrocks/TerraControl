# Integration Tests — TerraControl

To be performed manually before every merge to `main`.

## Current Checklist (Soft-AP, Device/Entity layer, switching model B)

Test setup: MainUnit (ESP32 DevKit V1) with its own access point, 3 Shelly Plug S Gen3 onboarded from
`wifi_config.h`, a ~50 W lamp on device 0, DHT22 on GPIO 25. Flash erased once (`pio run -t erase`).
Timed relay test: build with `-D HW_TEST_SEQUENCE` (see the comment above the sequence in `src/HardwareTest.cpp`
for parameters and expected behaviour).

| # | Test | Expected | 2026-11-29 |
|---|---|---|---|
| 1 | Boot with empty NVS | `test onboarding … ok` for all three plugs | ✅ |
| 2 | Plugs connect | status lines change from `OFFLINE (never seen)` to `online`, measurements appear | ✅ |
| 3 | Switch on (`FORCED_ON`) | `switch …on=true&toggle_after=30 -> 200`, `actual=on` | ✅ |
| 4 | Failsafe renewal | relay stays on 90 s with a 30 s failsafe, renewal about every 15 s | ✅ |
| 5 | Switch off (`FORCED_OFF`) | `switch …on=false -> 200`, `actual=off` | ✅ |
| 6 | No decision (`AUTO` without rule, or invalid sensor) | relay drops by itself via `toggle_after`, no `on=false` request | ✅ |
| 7 | Unplug a plug | `dev N offline`, retries every 30 s, other plugs unaffected | ✅ |
| 8 | Plug it back in | `dev N online` within 30 s | ✅ |
| 9 | Restart the MainUnit while a relay is on | no `switch` line after boot until a decision exists; relay only drops via its own timer | ✅ |
| 10 | DHT22 rule (proof of concept) | lamp off above 30 °C, on again below 28 °C, nothing switched in between | ✅ |
| 11 | No crash after >5 min | longest run ~25 min without restart | ✅ |

Log since 2026-12-24 (rows 3-6 and 9 show the older lines): only changes are logged. `switch on/off (<mode>)`
is the decision, `relay is on/off` the state reported by the plug. Successful switch requests and renewals
are silent, failed ones are a `[WARN]` with the HTTP status. A relay dropping by its own timer shows as
`relay is off` without a `switch off` before it.

### Daily schedule (2026-12-24)

Test setup: build with `-D ONE_TIME_SETUP`: on demand all day, on below 28 °C, off from 30 °C, measured by the
DHT22 on GPIO 27, relay 0 of device 0 (Plug S Gen3). Rows 1-7 with a 30 s failsafe, rows 8-9 with 120 s.
Minimum off time 60 s.

| # | Test | Expected | 2026-12-24 |
|---|---|---|---|
| 1 | Restart after storing the schedule | loaded from the NVS, relay switches on | ✅ |
| 2 | Relay on for longer than the failsafe | no `relay is off` (renewal works) | ✅ |
| 3 | Warm the sensor above 30 °C | `switch off`, `relay is off` within about 1 s | ✅ (30.2 °C) |
| 4 | Let it cool down | nothing between 30 and 28 °C, then `switch on` | ✅ (27.9 °C) |
| 5 | Pull the data line of the sensor | `relay is off` without `switch off` before it | ✅ |
| 6 | Reconnect the sensor right after the drop | relay stays off until the minimum off time is over | ✅ (62 s) |
| 7 | Reconnect it long after the drop | `relay is on` at once | ✅ |
| 8 | Restart the MainUnit while the relay is on | lamp stays on, `relay is on` together with `dev 0 online` | ✅ |
| 9 | Unplug the MainUnit | lamp goes off after 60-120 s | ✅ (109 s) |

Observed: a plug without connection to the MainUnit blinks red although its output is on. With a 30 s failsafe
the relay drops during flashing. A DHT22 whose data line was pulled stayed invalid until its supply was
interrupted as well.

Not yet tested on hardware: measurement from an `ApDevice` as input, switching by hand during a minimum time.

### Before the merge of the controller sprint (2026-12-25)

Test setup: 3 Plug S Gen3, lamp and daily schedule on device 0, build without `ONE_TIME_SETUP`.

| # | Test | Expected | 2026-12-25 |
|---|---|---|---|
| 1 | Start | all plugs online as soon as they have connected | ✅ 2, 6 and 7 s after `setup done` (before: 30-32 s) |
| 2 | Relay after the start | `relay is on` | ✅ 8 s after `setup done` |
| 3 | Unplug a plug (device 2) | `dev 2 offline`, retries about every 30 s, others unaffected | ✅ offline after < 20 s, retries every 33 s |
| 4 | Plug it back in | `dev 2 online` within about 30 s | ✅ |
| 5 | No crash after >5 min | no restart, no unexpected lines | ✅ |

Removing a device and onboarding a known one again have no user interface yet: covered by the native tests only.

Measured: JSON document 1565 of 6144 bytes (Plug S), worker stack 3368 bytes left of 14336. After a
MainUnit restart the plugs needed ~30 s to be online again (since 2026-12-25: 2-7 s, see above).

### Before the merge of the refactoring sprint (2026-12-25)

Test setup: 3 Plug S Gen3, lamp on device 0 with the test schedule (on below 28 °C, off from 30 °C, DHT22 on
GPIO 27, failsafe 120 s), normal build. Changed since the last run: read timeout, `HttpClient`, minimum off time.

| # | Test | Expected | 2026-12-25 |
|---|---|---|---|
| 1 | Start, plugs switched on later | all plugs online, `relay is on` | ✅ relay on 1 s after `dev 0 online` |
| 2 | Relay on for longer than the failsafe | no `relay is off`, no `offline` | ✅ about 15 min |
| 3 | Warm the sensor above 30 °C | `switch off`, `relay is off` within about 1 s | ✅ (30.0 °C, 1 s) |
| 4 | Let it cool down | nothing between 30 and 28 °C, then `switch on` | ✅ (27.9 °C, relay on after 1 s) |
| 5 | Whole run (17 min) | no `[WARN]`, no `[ERROR]`, no restart | ✅ |

Measured: worker stack 2272 bytes left of 14336.

Not covered here: the minimum off time after a plug dropped by itself (110 s passed before the relay was
switched on again, so the 60 s never applied) - native test `DropWhileOfflineStartsThePause`.

Still open: Power Strip Gen4 and Outdoor Plug S Gen3 (need their own templates), unknown MAC ignored.

---

> **Prototype results.** The checklist below documents tests run on the
> prototype (mDNS discovery, `DataHub`, `WiFiWorker`), before the Soft-AP
> and the Device/Entity redesign. Those modules no longer exist.

---

## Prototype Checklist

Test setup: 3 Shelly Gen2/3 devices with hardcoded MACs, ESP32 in local network.

### 1. mDNS Discovery

**Precondition:** All 3 Shellys plugged in and connected to WiFi.

- [x] Start ESP32 — All 3 Shellys found via mDNS and registered in DataHub
- [x] Check Serial log — No `[ERROR]` during discovery

---

### 2. MAC Verification

**Precondition:** One Shelly with unknown MAC in the network (e.g. temporarily add a foreign Shelly).

- [x] ESP32 attempts to contact unknown Shelly — MAC check fails, device is not added to DataHub
- [x] Check Serial log — device shows as `OFFLINE / never seen`, not switched

---

### 3. Switching

**Precondition:** All 3 Shellys found via mDNS, `online == true`.

- [x] Switch relay on (`turn=on`) — Shelly switches on, `getStatus()` confirms `output == true`
- [x] Switch relay off (`turn=off`) — Shelly switches off, `getStatus()` confirms `output == false`
- [x] Switch all 3 Shellys in sequence — No connection errors, all respond with HTTP 200

---

### 4. Stability Test

**Precondition:** Normal operation, all Shellys online.

- [x] Run ESP32 for >5 minutes — No crash, no watchdog reset (tested 3h)
- [x] Check Serial log after 5 minutes — No unexpected `[ERROR]`
- [x] Compare `[HEAP]` entries in Serial log — Free heap remains stable — no continuous decline

---

## Not yet tested (deliberately omitted)

**Offline/Online cycle** (unplugging and replugging a Shelly) — will be documented once the user-facing Shelly management is stable.
