#include "alarm_fsm.h"
#include <freertos/semphr.h>

static SemaphoreHandle_t stateMutex = nullptr;
static SystemState currentState = STATE_DISARMED;
static int hitCount = 0;
static int armCountdown = 0;

const char* alarm_fsm_state_to_str(SystemState state) {
    switch (state) {
        case STATE_DISARMED: return "DISARMED";
        case STATE_ARMING:   return "ARMING";
        case STATE_ARMED:    return "ARMED";
        case STATE_WARNING:  return "WARNING";
        case STATE_ALARM:    return "ALARM";
        default:             return "UNKNOWN";
    }
}

void alarm_fsm_init() {
    if (stateMutex == nullptr) {
        stateMutex = xSemaphoreCreateMutex();
    }

    if (stateMutex == nullptr) {
        Serial.println("[FSM] Error: failed to create state mutex");
        return;
    }

    if (xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        currentState = STATE_DISARMED;
        hitCount = 0;
        armCountdown = 0;
        xSemaphoreGive(stateMutex);
    }

    Serial.printf("[FSM] Initialized in state: %s\n", alarm_fsm_state_to_str(STATE_DISARMED));
}

void alarm_fsm_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

SystemState alarm_fsm_get_state() {
    SystemState state = STATE_DISARMED;
    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        state = currentState;
        xSemaphoreGive(stateMutex);
    }
    return state;
}

void alarm_fsm_set_state(SystemState newState) {
    SystemState prevState = STATE_DISARMED;
    bool changed = false;

    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        prevState = currentState;
        if (currentState != newState) {
            currentState = newState;
            changed = true;
        }
        xSemaphoreGive(stateMutex);
    }

    if (changed) {
        Serial.printf("[FSM] State: %s -> %s\n",
                      alarm_fsm_state_to_str(prevState),
                      alarm_fsm_state_to_str(newState));
    }
}

int alarm_fsm_get_hit_count() {
    int count = 0;
    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        count = hitCount;
        xSemaphoreGive(stateMutex);
    }
    return count;
}

void alarm_fsm_set_hit_count(int count) {
    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        hitCount = (count < 0) ? 0 : count;
        xSemaphoreGive(stateMutex);
    }
}

int alarm_fsm_get_arm_countdown() {
    int seconds = 0;
    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        seconds = armCountdown;
        xSemaphoreGive(stateMutex);
    }
    return seconds;
}

void alarm_fsm_set_arm_countdown(int seconds) {
    if (stateMutex != nullptr && xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
        armCountdown = (seconds < 0) ? 0 : seconds;
        xSemaphoreGive(stateMutex);
    }
}
