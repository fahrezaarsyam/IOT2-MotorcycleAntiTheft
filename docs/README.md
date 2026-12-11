# Hardware & Wiring Documentation

## Components

| Qty | Component | Used for |
|---|---|---|
| 1 | ESP32 DevKit V1 | Main controller (on-board LED on GPIO 2 is the status LED) |
| 1 | SW-420 vibration sensor module | Shock / tamper detection |
| 1 | Active buzzer 3.3V–5V | Arming beep, warning chirps, alarm siren |
| 1 | Breadboard | Prototyping |
| - | Jumper cables | Connections |
| 2 | Resistors (200 kΩ + 100 kΩ) | Battery voltage divider |
| 1 | 2-slot 18650 battery holder (series) + 2× 18650 batteries | Portable power (a USB power bank also works for the demo) |
| 1 | Tactile push button 6×6 mm (optional) | Lock/Unlock button on the optional 2nd ESP32 key fob |

## Wiring

| Component | Component pin | ESP32 pin |
|---|---|---|
| SW-420 | VCC | 3V3 |
| SW-420 | GND | GND |
| SW-420 | DO | GPIO 27 |
| Active buzzer | + / VCC | 3V3 |
| Active buzzer | − / GND | GND |
| Active buzzer | I/O (if 3-pin module) | GPIO 26 |
| Status LED | On-board LED | GPIO 2 (no wiring needed) |
| Battery holder | Red (+) | VIN |
| Battery holder | Black (−) | GND |
| Voltage divider | 200 kΩ from Battery + | Middle point |
| Voltage divider | Middle point | GPIO 34 |
| Voltage divider | 100 kΩ from middle point | GND |
| Key fob button (optional, 2nd ESP32) | One leg | GPIO 33 |
| Key fob button (optional, 2nd ESP32) | Other leg | GND |

If the buzzer only has 2 pins, connect + to GPIO 26 and − to GND.

When powered by a USB power bank, plug it into the ESP32's USB port and leave the battery holder and divider unconnected.

## Schematic

```
                 ESP32 DevKit V1
              +------------------+
 SW-420 DO ---| GPIO 27          |
 SW-420 VCC --| 3V3              |
 Buzzer VCC --| 3V3              |
 Buzzer I/O --| GPIO 26          |
              | GPIO 2 (on-board LED)
 Divider mid -| GPIO 34          |
 Battery + ---| VIN              |
 All GND -----| GND              |
              +------------------+

 Battery + ---[200 kΩ]---+---[100 kΩ]--- GND
                         |
                      GPIO 34
```

## Output Patterns

| State | Status LED (GPIO 2) | Buzzer (GPIO 26) |
|---|---|---|
| DISARMED | Off | Silent |
| ARMING | Slow blink (500 ms on / 500 ms off) | Silent, 1 short beep when the countdown reaches 0 |
| ARMED | Heartbeat (100 ms pulse every 2 s) | Silent |
| WARNING | Double blink | 2 short chirps |
| ALARM | Fast strobe (100 ms on / 100 ms off) | Pulsing siren (200 ms on / 200 ms off) |

## Hardware Validation

| # | Test | Expected result | Result |
|---|---|---|---|
| 1 | Power on from the 18650 holder | ESP32 boots, serial shows `[SW420] Ready` | |
| 2 | Tap the SW-420 while DISARMED | Nothing happens | |
| 3 | Disconnect the BLE key | LED slow blink for 30 s, then 1 short beep and heartbeat | |
| 4 | Tap the SW-420 once while ARMED | LED double blink, 2 chirps, serial shows `Vibration hit 1/5` | |
| 5 | Wait 3 s after one tap | Returns to ARMED heartbeat | |
| 6 | Shake the SW-420 5 times within 3 s | LED strobe and pulsing siren | |
| 7 | Press Silence (V5) on Blynk | Siren stops, back to ARMED | |
| 8 | Reconnect the BLE key | LED off, buzzer silent | |

## Photos

Circuit photos are stored in this folder (`docs/`).
