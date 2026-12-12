#include "power_mgmt.h"

#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#ifdef CONFIG_PM_ENABLE
#include <esp_pm.h>
#endif

namespace {

constexpr int kAdcResolutionBits = 12;
constexpr int kAdcSampleCount = 16;
constexpr float kDividerRatio = 2.0f;
constexpr uint32_t kBatteryEmptyMv = 3300;
constexpr uint32_t kBatteryFullMv = 4200;

struct PowerProfile {
    SystemState state;
    uint32_t cpuMhz;
    wifi_ps_type_t wifiPs;
    bool allowLightSleep;
};

constexpr PowerProfile kProfiles[] = {
    {STATE_DISARMED, 240, WIFI_PS_MIN_MODEM, false},
    {STATE_ARMING,   160, WIFI_PS_MIN_MODEM, false},
    {STATE_ARMED,     80, WIFI_PS_MAX_MODEM, true},
    {STATE_WARNING,  160, WIFI_PS_MIN_MODEM, false},
    {STATE_ALARM,    240, WIFI_PS_MIN_MODEM, false},
};

SemaphoreHandle_t s_powerMutex = nullptr;
SystemState s_currentProfileState = STATE_DISARMED;
bool s_profileInitialized = false;

const PowerProfile& find_profile(SystemState state) {
    for (const auto& profile : kProfiles) {
        if (profile.state == state) {
            return profile;
        }
    }
    return kProfiles[0];
}

void apply_wifi_sleep(wifi_ps_type_t psMode) {
    if (WiFi.getMode() != WIFI_MODE_NULL) {
        WiFi.setSleep(psMode);
    }
}

void configure_auto_light_sleep(bool enable) {
#ifdef CONFIG_PM_ENABLE
    esp_pm_config_esp32_t pmConfig = {
        .max_freq_mhz = enable ? 80 : 240,
        .min_freq_mhz = 80,
        .light_sleep_enable = enable,
    };
    esp_pm_configure(&pmConfig);
#else
    (void)enable;
#endif
}

uint32_t sample_battery_mv() {
    uint32_t sumMv = 0;
    for (int i = 0; i < kAdcSampleCount; ++i) {
        sumMv += analogReadMilliVolts(PIN_BATTERY_ADC);
    }
    const float pinMv = static_cast<float>(sumMv) / static_cast<float>(kAdcSampleCount);
    return static_cast<uint32_t>(pinMv * kDividerRatio);
}

int mv_to_battery_pct(uint32_t batteryMv) {
    if (batteryMv <= kBatteryEmptyMv) {
        return 0;
    }
    if (batteryMv >= kBatteryFullMv) {
        return 100;
    }
    const uint32_t span = kBatteryFullMv - kBatteryEmptyMv;
    return static_cast<int>(((batteryMv - kBatteryEmptyMv) * 100UL) / span);
}

}

void power_mgmt_init() {
    if (s_powerMutex == nullptr) {
        s_powerMutex = xSemaphoreCreateMutex();
    }

    pinMode(PIN_BATTERY_ADC, INPUT);
    analogReadResolution(kAdcResolutionBits);
    analogSetPinAttenuation(PIN_BATTERY_ADC, ADC_11db);

    s_profileInitialized = false;
    power_mgmt_update(STATE_DISARMED);
}

void power_mgmt_update(SystemState state) {
    if (s_powerMutex != nullptr && xSemaphoreTake(s_powerMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        return;
    }

    if (!s_profileInitialized || s_currentProfileState != state) {
        const PowerProfile& profile = find_profile(state);
        setCpuFrequencyMhz(profile.cpuMhz);
        apply_wifi_sleep(profile.wifiPs);
        configure_auto_light_sleep(profile.allowLightSleep);

        const bool wasSleeping = s_profileInitialized && find_profile(s_currentProfileState).allowLightSleep;
        if (profile.allowLightSleep && !wasSleeping) {
            Serial.printf("[POWER] Masuk SLEEP MODE (CPU %lu MHz, WiFi modem sleep MAX)\n",
                          static_cast<unsigned long>(profile.cpuMhz));
        } else if (!profile.allowLightSleep && wasSleeping) {
            Serial.printf("[POWER] Keluar dari SLEEP MODE (CPU %lu MHz)\n",
                          static_cast<unsigned long>(profile.cpuMhz));
        }

        s_currentProfileState = state;
        s_profileInitialized = true;
    }

    if (s_powerMutex != nullptr) {
        xSemaphoreGive(s_powerMutex);
    }
}

int power_mgmt_read_battery_pct() {
    if (s_powerMutex != nullptr && xSemaphoreTake(s_powerMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
        return 0;
    }

    const uint32_t batteryMv = sample_battery_mv();
    const int pct = mv_to_battery_pct(batteryMv);

    if (s_powerMutex != nullptr) {
        xSemaphoreGive(s_powerMutex);
    }
    return pct;
}
