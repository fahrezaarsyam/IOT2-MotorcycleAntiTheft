// BLE_AUTH_H
#ifndef BLE_AUTH_H
#define BLE_AUTH_H

#include <Arduino.h>
#include "config.h"

void ble_auth_init();
void ble_auth_task(void* pvParameters);
BleKeyStatus ble_auth_get_status();
bool ble_auth_is_key_connected();

#endif
