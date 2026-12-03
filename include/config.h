// CONFIG_H
#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// GPIO pinout
#define PIN_LED_STATUS   2
#define PIN_SW420        27
#define PIN_BUZZER       26
#define PIN_BATTERY_ADC  34

// Timing and hit thresholds
#define AUTO_ARM_DURATION_SEC   30
#define HIT_WINDOW_MS           3000
#define ALARM_HIT_THRESHOLD     5

enum SystemState {
    STATE_DISARMED,
    STATE_ARMING,
    STATE_ARMED,
    STATE_WARNING,
    STATE_ALARM
};

enum BleKeyStatus {
    BLE_CONNECTED,
    BLE_DISCONNECTED,
    BLE_REJECTED
};

// Blynk virtual pins (V0 - V6)
#define VPIN_STATE          0
#define VPIN_BLE_KEY        1
#define VPIN_ARM_TIMER      2
#define VPIN_HIT_COUNT      3
#define VPIN_BATTERY        4
#define VPIN_CMD_SILENCE    5
#define VPIN_CMD_ARM_DISARM 6

#endif
