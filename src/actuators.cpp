#include "actuators.h"
#include "alarm_fsm.h"

void actuators_init() {
    pinMode(PIN_LED_STATUS, OUTPUT);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_LED_STATUS, LOW);
    digitalWrite(PIN_BUZZER, LOW);
}

void actuators_beep_armed() {
    digitalWrite(PIN_BUZZER, HIGH);
    vTaskDelay(pdMS_TO_TICKS(150));
    digitalWrite(PIN_BUZZER, LOW);
}

void actuators_task(void* pvParameters) {
    (void)pvParameters;

    SystemState lastState = STATE_DISARMED;
    int ticks = 0;

    for (;;) {
        SystemState state = alarm_fsm_get_state();

        if (state != lastState) {
            if (lastState == STATE_ARMING && state == STATE_ARMED) {
                actuators_beep_armed();
            }
            lastState = state;
            ticks = 0;
        }

        bool ledOn = false;
        bool buzzerOn = false;

        if (state == STATE_ARMING) {
            ledOn = (ticks % 10) < 5;
        } else if (state == STATE_ARMED) {
            ledOn = (ticks % 20) == 0;
        } else if (state == STATE_WARNING) {
            ledOn = (ticks % 10) == 0 || (ticks % 10) == 2;
            buzzerOn = (ticks == 0) || (ticks == 2);
        } else if (state == STATE_ALARM) {
            ledOn = (ticks % 2) == 0;
            buzzerOn = (ticks % 4) < 2;
        }

        digitalWrite(PIN_LED_STATUS, ledOn ? HIGH : LOW);
        digitalWrite(PIN_BUZZER, buzzerOn ? HIGH : LOW);

        ticks++;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
