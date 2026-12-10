#include "blynk_wifi.h"
#include "secrets.h"
#include "alarm_fsm.h"
#include "ble_auth.h"
#include "power_mgmt.h"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

namespace {
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 10000;
constexpr uint32_t BLYNK_RECONNECT_INTERVAL_MS = 5000;
constexpr uint32_t TELEMETRY_HEARTBEAT_MS = 2000;
constexpr uint32_t TASK_LOOP_DELAY_MS = 50;

uint32_t lastWifiAttemptMs = 0;
uint32_t lastBlynkAttemptMs = 0;
uint32_t lastTelemetryPushMs = 0;

// Cached telemetry values to push immediately on state change
int lastSentState = -1;
int lastSentBle = -1;
int lastSentCountdown = -1;
int lastSentHits = -1;
int lastSentBattery = -1;

const char* bleStatusToStr(BleKeyStatus status) {
    switch (status) {
        case BLE_CONNECTED:    return "CONNECTED";
        case BLE_DISCONNECTED: return "DISCONNECTED";
        case BLE_REJECTED:     return "REJECTED";
        default:               return "UNKNOWN";
    }
}

void ensureWifiAndBlynkConnected() {
    const uint32_t now = millis();

    if (WiFi.status() != WL_CONNECTED) {
        if (now - lastWifiAttemptMs >= WIFI_RECONNECT_INTERVAL_MS) {
            lastWifiAttemptMs = now;
            Serial.println("[WiFi] Reconnecting to AP...");
            WiFi.disconnect(false, false);
            WiFi.begin(WIFI_SSID, WIFI_PASS);
        }
        return;
    }

    if (!Blynk.connected()) {
        if (now - lastBlynkAttemptMs >= BLYNK_RECONNECT_INTERVAL_MS) {
            lastBlynkAttemptMs = now;
            Serial.println("[Blynk] Connecting to Blynk Cloud...");
            // Non-blocking connect attempt (timeout = 0)
            Blynk.connect(0);
        }
    }
}
}  // namespace

// V5: remote silence siren (momentary button: 1 = trigger silence)
BLYNK_WRITE(V5) {
    int value = param.asInt();
    if (value == 1) {
        Serial.println("[Blynk] V5 received: Silence alarm");
        alarm_fsm_silence_alarm();
        // Reset momentary switch state in UI and sync status immediately
        Blynk.virtualWrite(VPIN_CMD_SILENCE, 0);
        blynk_wifi_publish_status();
    }
}

// V6: remote manual arm/disarm override (1 = force arm, 0 = force disarm)
BLYNK_WRITE(V6) {
    int value = param.asInt();
    if (value == 1) {
        Serial.println("[Blynk] V6 received: Force ARM");
        alarm_fsm_force_arm();
    } else {
        Serial.println("[Blynk] V6 received: Force DISARM");
        alarm_fsm_force_disarm();
    }
    blynk_wifi_publish_status();
}

// Sync latest device telemetry & switch position when Blynk connects
BLYNK_CONNECTED() {
    Serial.println("[Blynk] Connected to cloud");
    lastSentState = -1;  // Force full V0-V4 sync on connect
    blynk_wifi_publish_status();
    SystemState st = alarm_fsm_get_state();
    int armSwitch = (st == STATE_ARMED || st == STATE_ARMING ||
                     st == STATE_WARNING || st == STATE_ALARM)
                        ? 1
                        : 0;
    Blynk.virtualWrite(VPIN_CMD_ARM_DISARM, armSwitch);
}

void blynk_wifi_init() {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    lastWifiAttemptMs = millis();

    // Configure Blynk without blocking boot (unlike Blynk.begin)
    Blynk.config(BLYNK_AUTH_TOKEN);
    Serial.println("[Blynk] Non-blocking Wi-Fi & Blynk initialized");
}

void blynk_wifi_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        ensureWifiAndBlynkConnected();

        if (WiFi.status() == WL_CONNECTED && Blynk.connected()) {
            Blynk.run();
            blynk_wifi_publish_status();
        }

        vTaskDelay(pdMS_TO_TICKS(TASK_LOOP_DELAY_MS));
    }
}

void blynk_wifi_publish_status() {
    if (WiFi.status() != WL_CONNECTED || !Blynk.connected()) {
        return;
    }

    const SystemState state = alarm_fsm_get_state();
    const BleKeyStatus bleStatus = ble_auth_get_status();
    const int countdown = alarm_fsm_get_arm_countdown();
    const int hits = alarm_fsm_get_hit_count();
    const int batteryPct = power_mgmt_read_battery_pct();

    const uint32_t now = millis();
    const bool changed = (static_cast<int>(state) != lastSentState) ||
                         (static_cast<int>(bleStatus) != lastSentBle) ||
                         (countdown != lastSentCountdown) ||
                         (hits != lastSentHits) ||
                         (batteryPct != lastSentBattery);

    if (!changed && (now - lastTelemetryPushMs < TELEMETRY_HEARTBEAT_MS)) {
        return;
    }

    lastTelemetryPushMs = now;
    lastSentState = static_cast<int>(state);
    lastSentBle = static_cast<int>(bleStatus);
    lastSentCountdown = countdown;
    lastSentHits = hits;
    lastSentBattery = batteryPct;

    Blynk.virtualWrite(VPIN_STATE, alarm_fsm_state_to_str(state));
    Blynk.virtualWrite(VPIN_BLE_KEY, bleStatusToStr(bleStatus));
    Blynk.virtualWrite(VPIN_ARM_TIMER, countdown);
    Blynk.virtualWrite(VPIN_HIT_COUNT, hits);
    Blynk.virtualWrite(VPIN_BATTERY, batteryPct);

    // Keep V6 switch aligned with current armed/disarmed posture
    const int armSwitch = (state == STATE_ARMED || state == STATE_ARMING ||
                           state == STATE_WARNING || state == STATE_ALARM)
                              ? 1
                              : 0;
    Blynk.virtualWrite(VPIN_CMD_ARM_DISARM, armSwitch);
}

void blynk_wifi_publish_event(const char* eventCode, const char* msg, int hits) {
    if (WiFi.status() != WL_CONNECTED || !Blynk.connected()) {
        Serial.printf("[Blynk] Offline - skipped event '%s' (hits=%d)\n",
                      eventCode ? eventCode : "null", hits);
        return;
    }

    char payload[128];
    snprintf(payload, sizeof(payload), "%s (hits: %d)",
             msg ? msg : "Tamper detected", hits);

    const char* code = (eventCode && eventCode[0] != '\0') ? eventCode : "tamper_alarm";
    Blynk.logEvent(code, String(payload));
    Serial.printf("[Blynk] Event logged: %s -> %s\n", code, payload);
}