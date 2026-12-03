#include "ble_auth.h"

// TODO: include BLE headers

void ble_auth_init() {
    // TODO: initialize BLE server and auth callbacks
}

void ble_auth_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        // TODO: monitor BLE connection state
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

BleKeyStatus ble_auth_get_status() {
    return BLE_DISCONNECTED;
}

bool ble_auth_is_key_connected() {
    return false;
}
