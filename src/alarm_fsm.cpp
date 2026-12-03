#include "alarm_fsm.h"

void alarm_fsm_init() {
    // TODO: initialize mutex and software timers (30s auto-arm, 3s hit window)
}

void alarm_fsm_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        // TODO: handle state transitions and SW-420 hit queue
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

SystemState alarm_fsm_get_state() {
    return STATE_DISARMED;
}

void alarm_fsm_set_state(SystemState newState) {
    (void)newState;
}

int alarm_fsm_get_hit_count() {
    return 0;
}

int alarm_fsm_get_arm_countdown() {
    return 0;
}
