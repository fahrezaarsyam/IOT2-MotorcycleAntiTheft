// SENSOR_SW420_H
#ifndef SENSOR_SW420_H
#define SENSOR_SW420_H

#include <Arduino.h>
#include "config.h"

void sensor_sw420_init();
QueueHandle_t sensor_sw420_get_queue();

#endif
