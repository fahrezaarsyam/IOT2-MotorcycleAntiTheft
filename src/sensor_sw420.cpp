#include "sensor_sw420.h"

static QueueHandle_t hitQueue = nullptr;
static volatile uint32_t lastHitMs = 0;

static void IRAM_ATTR sw420_isr() {
    uint32_t now = millis();
    if (now - lastHitMs < 200) {
        return;
    }
    lastHitMs = now;
    xQueueSendFromISR(hitQueue, &now, NULL);
}

void sensor_sw420_init() {
    hitQueue = xQueueCreate(16, sizeof(uint32_t));
    if (hitQueue == nullptr) {
        Serial.println("[SW420] Error: failed to create hit queue");
        return;
    }

    pinMode(PIN_SW420, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_SW420), sw420_isr, RISING);
    Serial.println("[SW420] Ready");
}

QueueHandle_t sensor_sw420_get_queue() {
    return hitQueue;
}
