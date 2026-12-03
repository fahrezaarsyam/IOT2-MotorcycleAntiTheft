#include "actuators.h"
#include "alarm_fsm.h"
#include "ble_auth.h"
#include "blynk_wifi.h"
#include "config.h"
#include "power_mgmt.h"
#include "sensor_sw420.h"
#include <Arduino.h>

void setup() {
  Serial.begin(115200);

  sensor_sw420_init();
  actuators_init();
  power_mgmt_init();
  alarm_fsm_init();
  ble_auth_init();
  blynk_wifi_init();

  // TODO: create and pin FreeRTOS tasks to Core 0 and Core 1
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
