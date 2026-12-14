# IOT2-MotorcycleAntiTheft (BikeGuard)

An ESP32 motorcycle anti-theft system. The bike arms itself 30 seconds after the owner's BLE key leaves, an SW-420 vibration sensor tells a single bump apart from real tampering, and the owner gets a push notification through Blynk. The firmware runs on FreeRTOS across both ESP32 cores.

Final project for the Real Time System and Internet of Things course, Department of Electrical Engineering, Universitas Indonesia.

---

## i. Introduction

### Problem

Motorcycles are the most common private vehicle in Indonesia and one of the easiest to steal. Typical bike alarms have three problems:

1. The owner has to remember to arm them with a remote.
2. Simple vibration alarms go off on every bump (a passing truck, wind, someone leaning on the seat), so owners end up switching them off.
3. The siren is only heard near the bike, so an owner inside a building never finds out.

### Solution

BikeGuard is an ESP32 module that sits under the seat.

- **BLE owner key.** The ESP32 runs a BLE GATT server. The owner's phone connects, reads a random 16-byte challenge, and writes back the six-digit passkey or an HMAC-SHA256 of the challenge. While an authenticated key is connected, the bike stays **DISARMED**.
- **Auto-arm.** When the authenticated key disconnects, a 30-second countdown starts. At zero the bike is **ARMED**.
- **Tamper filter.** While armed, the first vibration hit gives a **WARNING** (two chirps). Five hits within 3 seconds raise the **ALARM** (siren, strobe LED and a Blynk push notification). Fewer hits and the system drops back to ARMED when the window closes.
- **Remote monitoring.** State, key status, countdown, hit count and battery reading are sent to Blynk. The owner can silence the siren or sound it on purpose from the Blynk app or the web dashboard.

### Acceptance criteria

| # | Criterion |
|---|---|
| 1 | Disarm within 1 s after the key writes a valid passkey or HMAC response |
| 2 | Start a 30 s countdown when the authenticated key disconnects, arm at zero |
| 3 | Reject a wrong response or no response within 30 s, without changing the alarm state |
| 4 | Armed: 1 hit → WARNING, 5 hits within 3 s → ALARM, fewer hits → back to ARMED |
| 5 | ALARM sends a Blynk push notification; dashboard shows state, key, countdown, hits |
| 6 | Siren can be silenced and sounded remotely |
| 7 | FreeRTOS tasks on both cores with a queue, mutexes and software timers; Wi-Fi stays in modem sleep while BLE is on |

---

## ii. Implementation

### Hardware

| Qty | Component | Used for |
|---|---|---|
| 1 | ESP32 DevKit V1 (30-pin) | Main controller; on-board LED (GPIO 2) is the status LED |
| 1 | SW-420 vibration sensor module | Shock / tamper detection |
| 1 | Active buzzer 3.3–5 V | Arming beep, warning chirps, siren |
| 1 | USB power bank | Power for the prototype (through the ESP32 USB port) |
| 1 | Breadboard + jumper wires | Prototyping |
| 2 | 18650 cells + 2-slot series holder (optional) | Battery option to VIN instead of the power bank |
| 2 | Resistors 200 kΩ + 100 kΩ (optional) | Battery voltage divider on GPIO 34 (18650 option only) |

### Wiring

| Component | Pin | ESP32 |
|---|---|---|
| SW-420 | VCC / GND / DO | 3V3 / GND / GPIO 27 |
| Active buzzer (3-pin module) | VCC / GND / I/O | 3V3 / GND / GPIO 26 |
| Active buzzer (2-pin) | + / − | GPIO 26 / GND |
| Status LED | on-board | GPIO 2 (no wiring) |
| Power bank | USB | ESP32 USB port |
| 18650 pack (optional) | + / − | VIN / GND |
| Divider (optional) | 200 kΩ from Battery +, 100 kΩ to GND, middle point | GPIO 34 |

![Wiring diagram](docs/wiring_diagram.png)

![Breadboard prototype](docs/circuit_photo.jpg)

More hardware notes are in [`docs/README.md`](docs/README.md).

### Firmware layout

```
include/
  config.h            pins, timings, enums, Blynk virtual pins
  secrets.h.example   template for Wi-Fi and Blynk credentials
  *.h                 module headers
src/
  main.cpp            setup(): init modules, create the five tasks
  alarm_fsm.cpp       state machine, state mutex, ArmTimer, HitWindowTimer
  sensor_sw420.cpp    SW-420 ISR (200 ms debounce) -> hit queue
  actuators.cpp       LED and buzzer patterns per state
  ble_auth.cpp        BLE GATT server, challenge-response, auth timeout
  blynk_wifi.cpp      Wi-Fi + Blynk connection, telemetry, V5/V6 handlers
  power_mgmt.cpp      CPU frequency and Wi-Fi sleep per state, battery ADC
dashboard/
  index.html          web widget that talks to the Blynk HTTPS API
```

### FreeRTOS tasks

| Task | Core | Priority | Period / trigger | Job |
|---|:---:|:---:|---|---|
| AlarmFSM | 1 | 3 | Hit queue | Counts vibration hits, drives WARNING and ALARM |
| Actuators | 1 | 1 | 100 ms | LED and buzzer patterns |
| BleAuth | 0 | 2 | 200 ms | Auth timeout, status notify, key arrive/leave → FSM |
| BlynkWiFi | 0 | 2 | 50 ms | Wi-Fi/Blynk reconnect, `Blynk.run()`, telemetry, event |
| PowerMgmt | 0 | 1 | 1 s | CPU MHz and Wi-Fi modem sleep per state |
| ArmTimer | timer task | – | 1 s periodic | 30 s auto-arm countdown |
| HitWindowTimer | timer task | – | 3 s one-shot | Closes the vibration window |

The SW-420 interrupt pushes a timestamp into a 16-item queue, and the AlarmFSM task (highest priority, core 1) processes it right away. All state data sits behind one mutex. BLE callbacks only set flags; the BleAuth task turns them into `alarm_fsm_on_ble_connected()` / `alarm_fsm_on_ble_disconnected()` calls.

### State machine

| From | Event | To |
|---|---|---|
| (boot) | – | DISARMED |
| DISARMED | authenticated key disconnects | ARMING (30 s) |
| ARMING | countdown = 0 (1 beep) | ARMED |
| ARMED | 1st hit (opens 3 s window) | WARNING |
| WARNING | 5th hit within 3 s | ALARM (+ `tamper_alarm` event) |
| WARNING | window expires | ARMED |
| WARNING / ALARM | V5 = 1 (silence) | ARMED |
| any | key authenticated again | DISARMED |
| any | V6 = 1 (sound alarm) | ALARM |

### Output patterns

| State | Status LED (GPIO 2) | Buzzer (GPIO 26) |
|---|---|---|
| DISARMED | Off | Silent |
| ARMING | Slow blink (500 ms on / 500 ms off) | Silent, 1 short beep when armed |
| ARMED | Heartbeat (100 ms every 2 s) | Silent |
| WARNING | Double blink | 2 short chirps |
| ALARM | Fast strobe (100 ms on / 100 ms off) | Pulsing siren (200 ms on / 200 ms off) |

### BLE key

| Item | Value |
|---|---|
| Device name | `BikeGuard-BLE` |
| Service | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Challenge (read, notify) | `6e400002-…` – 16 random bytes, new on every connection |
| Auth response (write) | `6e400003-…` |
| Status (read, notify) | `6e400004-…` – `CONNECTED`, `DISCONNECTED` or `REJECTED` |
| Passkey | `123456` by default (`BLE_PASSKEY`) |
| Auth timeout | 30 s, then REJECTED and disconnected |

The response can be either:

- the passkey as text, for example `123456`, or
- `HMAC-SHA256(key = passkey, message = challenge)`, as 32 raw bytes or 64 hex characters.

Computing the HMAC response for a challenge read from the phone:

```python
import hmac, hashlib
challenge = bytes.fromhex("PASTE_THE_16_BYTE_CHALLENGE_HEX")
print(hmac.new(b"123456", challenge, hashlib.sha256).hexdigest())
```

With nRF Connect: connect to `BikeGuard-BLE`, enable notifications on the status characteristic, then write the passkey (or the hex HMAC) as UTF-8 text to the auth response characteristic. The status changes to `CONNECTED` and the bike disarms. Disconnecting starts the 30 s countdown.

### Blynk setup

Create a template with these datastreams:

| Pin | Type | Direction | Content |
|---|---|---|---|
| V0 | String | Device → cloud | State: DISARMED, ARMING, ARMED, WARNING, ALARM |
| V1 | String | Device → cloud | BLE key: CONNECTED, DISCONNECTED, REJECTED |
| V2 | Integer 0–30 | Device → cloud | Auto-arm countdown (s) |
| V3 | Integer 0–5 | Device → cloud | Hits in the current window |
| V4 | Integer 0–100 | Device → cloud | Battery (%) |
| V5 | Integer 0–1 | Cloud → device | Silence button (1 = silence) |
| V6 | Integer 0–1 | Cloud → device | Sound alarm button (1 = siren on) |

Add an event with code `tamper_alarm` and turn on push notifications for it. V0–V4 are sent when a value changes, and at least every 2 s.

### Build and flash

Requires [PlatformIO](https://platformio.org/) (VS Code extension or CLI).

```bash
cp include/secrets.h.example include/secrets.h
# edit include/secrets.h: BLYNK_TEMPLATE_ID, BLYNK_TEMPLATE_NAME, BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASS
pio run -t upload
pio device monitor -b 115200
```

`platformio.ini` uses the `huge_app.csv` partition so Wi-Fi, BLE and Blynk fit in one image. `include/secrets.h` is git-ignored; never commit it.

To change the BLE passkey, add `#define BLE_PASSKEY 654321` to `secrets.h`.

### Web dashboard

Open `dashboard/index.html` in a browser, pick the Blynk server region (`sgp1`, `blr1` or `fra1`), paste the device auth token and press **Sync**. The widget polls V0–V3 every 2 s and has **Sound Alarm** (V6) and **Silence Alarm** (V5) buttons. Without a token it runs in demo mode. The token is only kept in the page while it is open.

![Web dashboard](docs/dashboard.png)

---

## iii. Testing and Evaluation

### Setup

The ESP32, SW-420 and buzzer on a breadboard, powered by a USB power bank. A phone running nRF Connect was the BLE key. The serial monitor (115200 baud), the Blynk app and the web dashboard were open during the tests.

### Results

| # | Test | Expected result | Result |
|---|---|---|:---:|
| 1 | Power on from the USB power bank | ESP32 boots, serial shows `[SW420] Ready` | Pass |
| 2 | Tap the SW-420 while DISARMED | Nothing happens | Pass |
| 3 | Disconnect the authenticated BLE key | LED slow blink for 30 s, then 1 beep and heartbeat | Pass |
| 4 | Tap once while ARMED | Double blink, 2 chirps, serial `Vibration hit 1/5` | Pass |
| 5 | Wait 3 s after one tap | Back to ARMED heartbeat | Pass |
| 6 | Shake 5 times within 3 s | Strobe LED, pulsing siren, push notification on phone | Pass |
| 7 | Press Silence (V5) | Siren stops, back to ARMED | Pass |
| 8 | Reconnect the key and send the passkey | LED off, buzzer silent, DISARMED | Pass |
| 9 | Send a wrong passkey | Status REJECTED, device disconnected, state unchanged | Pass |
| 10 | Press Sound Alarm (V6) on the dashboard | Siren and strobe, dashboard shows ALARM within about 2 s | Pass |

### Evaluation

All seven acceptance criteria are met on the prototype. The 3-second window stops single bumps from triggering the siren, and a fresh random challenge on every connection means cloning the key's name or MAC address is not enough to disarm the bike.

Known limitations:

- **No key fob firmware yet.** The owner uses a BLE app and sends the passkey by hand.
- **Weak key check.** The plain passkey is accepted as well as the HMAC, and the HMAC key is the same passkey. BLE pairing is not enforced because the security callbacks in `ble_auth.cpp` are not registered, so the link is not encrypted.
- **No arm at boot.** After power-up the system waits in DISARMED for a key. Cutting and restoring power leaves the bike unarmed.
- **Battery formula.** `power_mgmt.cpp` assumes one cell behind a 1:2 divider (3.3–4.2 V). For the 2S pack with the 200 k/100 k divider it should be ×3 and 6.6–8.4 V. With the power bank, GPIO 34 is unconnected and V4 means nothing.
- **Cloud only.** Alerts need the Wi-Fi hotspot and Blynk Cloud, use the Blynk TCP protocol without SSL, and events raised while offline are dropped.
- **Dashboard.** No battery (V4) or event history, and no remote arm/disarm (the `alarm_fsm_force_arm()` / `force_disarm()` functions exist but are not wired to a pin).
- **Power.** Wi-Fi and BLE stay on while armed, so there is no deep sleep, and battery life was not measured. The buzzer is driven straight from GPIO 26; a louder buzzer needs a transistor.

---

## iv. Conclusion

BikeGuard arms itself when the owner's BLE key leaves, separates tampering from single bumps with a 3-second hit window, and alerts the owner through Blynk. The firmware splits the work over both ESP32 cores with FreeRTOS tasks, an ISR-fed queue, mutexes, software timers and per-state power profiles. All ten hardware tests passed on the breadboard prototype.

Future work: ESP32 key fob firmware, enforced LE Secure Connections pairing with an HMAC-only check and a separate secret, arming at boot, the corrected battery formula, an encrypted cloud link, the home alert node, and battery-life measurements.

---

## v. References

1. Espressif Systems, "ESP32 Series Datasheet." https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf
2. Espressif Systems, "FreeRTOS," ESP-IDF Programming Guide v4.4. https://docs.espressif.com/projects/esp-idf/en/v4.4/esp32/api-reference/system/freertos.html
3. FreeRTOS, "Queues." https://www.freertos.org/Embedded-RTOS-Queues.html
4. FreeRTOS, "Software timers." https://www.freertos.org/RTOS-software-timer.html
5. FreeRTOS, "Mutexes." https://www.freertos.org/Real-time-embedded-RTOS-mutexes.html
6. Espressif Systems, "Wi-Fi Driver: ESP32 Wi-Fi power-saving mode," ESP-IDF v4.4. https://docs.espressif.com/projects/esp-idf/en/v4.4/esp32/api-guides/wifi.html
7. Espressif Systems, "Analog to Digital Converter (ADC)," ESP-IDF v4.4. https://docs.espressif.com/projects/esp-idf/en/v4.4/esp32/api-reference/peripherals/adc.html
8. Bluetooth SIG, "Core Specification." https://www.bluetooth.com/specifications/specs/core-specification/
9. H. Krawczyk, M. Bellare, R. Canetti, "HMAC: Keyed-Hashing for Message Authentication," RFC 2104, 1997. https://www.rfc-editor.org/rfc/rfc2104
10. Espressif Systems, "Arduino core for the ESP32." https://github.com/espressif/arduino-esp32
11. Blynk, "Blynk library for embedded hardware." https://github.com/blynkkk/blynk-library
12. Blynk, "Device HTTPS API." https://docs.blynk.io/en/blynk.cloud/device-https-api
13. PlatformIO Labs, "Espressif 32." https://docs.platformio.org/en/latest/platforms/espressif32.html
14. Badan Pusat Statistik, "Statistik Kriminal 2024/2025," Dec. 2025. https://www.bps.go.id/id/publication/2025/12/12/2edc8ea4c35b19ba912fc7e4/statistik-kriminal-2024-2025.html
