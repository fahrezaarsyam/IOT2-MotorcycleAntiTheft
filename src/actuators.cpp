#include "actuators.h"

void actuators_init() {
    // TODO: configure PIN_LED_STATUS and PIN_BUZZER as OUTPUT
}

void actuators_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        // TODO: update LED pattern and buzzer based on SystemState
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void actuators_beep_armed() {
    // TODO: emit short beep when system transitions to ARMED
}
