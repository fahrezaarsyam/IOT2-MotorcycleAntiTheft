// POWER_MGMT_H
#ifndef POWER_MGMT_H
#define POWER_MGMT_H

#include <Arduino.h>
#include "config.h"

void power_mgmt_init();
void power_mgmt_update(SystemState state);
int power_mgmt_read_battery_pct();

#endif
