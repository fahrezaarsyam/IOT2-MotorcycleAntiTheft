// ACTUATORS_H
#ifndef ACTUATORS_H
#define ACTUATORS_H

#include <Arduino.h>
#include "config.h"

void actuators_init();
void actuators_task(void* pvParameters);
void actuators_beep_armed();

#endif
