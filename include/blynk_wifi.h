// BLYNK_WIFI_H
#ifndef BLYNK_WIFI_H
#define BLYNK_WIFI_H

#include <Arduino.h>
#include "config.h"

void blynk_wifi_init();
void blynk_wifi_task(void* pvParameters);
void blynk_wifi_publish_status();
void blynk_wifi_publish_event(const char* eventCode, const char* msg, int hits);

#endif
