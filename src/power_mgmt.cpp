#include "power_mgmt.h"

void power_mgmt_init() {
    // TODO: configure power management and battery ADC
}

void power_mgmt_update(SystemState state) {
    (void)state;
    // TODO: adjust sleep/CPU frequency based on state
}

int power_mgmt_read_battery_pct() {
    return 100;
}
