#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "actuators.h"
#include "alarm_fsm.h"
#include "ble_auth.h"
#include "blynk_wifi.h"
#include "config.h"
#include "power_mgmt.h"
#include "sensor_sw420.h"

static QueueHandle_t vibrationQueue = nullptr;

// Periodically sync power profile with the current FSM state on Core 0
static void power_mgmt_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        power_mgmt_update(alarm_fsm_get_state());
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void setup() {
    Serial.begin(115200);
    Serial.println("[MAIN] Booting BikeGuard ESP32...");

    // Initialize mutex, timers, queues, and hardware before spawning tasks
    alarm_fsm_init();
    sensor_sw420_init();
    actuators_init();
    power_mgmt_init();
    ble_auth_init();
    blynk_wifi_init();

    // Reuse the SW-420 queue if created by sensor_sw420_init(), else create a fallback
    vibrationQueue = sensor_sw420_get_queue();
    if (vibrationQueue == nullptr) {
        vibrationQueue = xQueueCreate(16, sizeof(uint32_t));
        if (vibrationQueue == nullptr) {
            Serial.println("[MAIN] Error: failed to create vibration queue");
        }
    }

    // Core 0: Wi-Fi/Blynk, BLE, and power management
    if (xTaskCreatePinnedToCore(blynk_wifi_task, "BlynkWiFi", 6144, nullptr, 2, nullptr, 0) != pdPASS) {
        Serial.println("[MAIN] Error: failed to create BlynkWiFi task");
    }
    if (xTaskCreatePinnedToCore(ble_auth_task, "BleAuth", 4096, nullptr, 2, nullptr, 0) != pdPASS) {
        Serial.println("[MAIN] Error: failed to create BleAuth task");
    }
    if (xTaskCreatePinnedToCore(power_mgmt_task, "PowerMgmt", 2048, nullptr, 1, nullptr, 0) != pdPASS) {
        Serial.println("[MAIN] Error: failed to create PowerMgmt task");
    }

    // Core 1: real-time alarm FSM and LED/buzzer actuators
    if (xTaskCreatePinnedToCore(alarm_fsm_task, "AlarmFSM", 4096, (void*)vibrationQueue, 3, nullptr, 1) != pdPASS) {
        Serial.println("[MAIN] Error: failed to create AlarmFSM task");
    }
    if (xTaskCreatePinnedToCore(actuators_task, "Actuators", 2048, nullptr, 1, nullptr, 1) != pdPASS) {
        Serial.println("[MAIN] Error: failed to create Actuators task");
    }

    Serial.println("[MAIN] FreeRTOS tasks started on Core 0 and Core 1");
}

void loop() {
    vTaskDelay(pdMS_TO_TICKS(1000));
}
