#include "blynk_wifi.h"
#include "secrets.h"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

// V5: remote silence siren
BLYNK_WRITE(V5) {
    int value = param.asInt();
    (void)value;
}

// V6: remote manual arm/disarm
BLYNK_WRITE(V6) {
    int value = param.asInt();
    (void)value;
}

void blynk_wifi_init() {
    // TODO: connect Wi-Fi using WIFI_SSID/WIFI_PASS and initialize Blynk
}

void blynk_wifi_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        // TODO: run Blynk loop and publish status updates
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void blynk_wifi_publish_status() {
    // TODO: write state, BLE status, countdown, hits, and battery to V0-V4
}

void blynk_wifi_publish_event(const char* eventCode, const char* msg, int hits) {
    (void)eventCode;
    (void)msg;
    (void)hits;
    // TODO: send event via Blynk.logEvent()
}
