#include "ble_auth.h"
#include "alarm_fsm.h"
#include "power_mgmt.h"
#include "secrets.h"

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <cstdio>
#include <cstring>
#include <esp_gap_ble_api.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <mbedtls/md.h>

#ifndef BLE_PASSKEY
#define BLE_PASSKEY 123456
#endif

namespace {

constexpr char kDeviceName[] = "BikeGuard-BLE";
constexpr char kAuthServiceUuid[] = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
constexpr char kChallengeCharUuid[] = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";
constexpr char kAuthResponseCharUuid[] = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";
constexpr char kAuthStatusCharUuid[] = "6e400004-b5a3-f393-e0a9-e50e24dcca9e";

constexpr size_t kChallengeLen = 16;
constexpr size_t kHmacLen = 32;
constexpr uint32_t kAuthTimeoutMs = 15000;
constexpr uint32_t kRejectedHoldMs = 5000;

SemaphoreHandle_t s_bleMutex = nullptr;
BLEServer* s_pServer = nullptr;
BLECharacteristic* s_pChallengeChar = nullptr;
BLECharacteristic* s_pStatusChar = nullptr;

BleKeyStatus s_status = BLE_DISCONNECTED;
uint16_t s_connId = 0;
bool s_linkConnected = false;
bool s_linkEncrypted = false;
bool s_hmacVerified = false;
bool s_pendingDisconnect = false;
bool s_pendingRestartAdv = false;
bool s_wasAuthenticated = false;
TickType_t s_connectTick = 0;
TickType_t s_rejectedTick = 0;
uint8_t s_challenge[kChallengeLen] = {0};

const char* status_to_str(BleKeyStatus status) {
    switch (status) {
        case BLE_CONNECTED:
            return "CONNECTED";
        case BLE_REJECTED:
            return "REJECTED";
        case BLE_DISCONNECTED:
        default:
            return "DISCONNECTED";
    }
}

void update_status_char(BleKeyStatus status) {
    if (s_pStatusChar != nullptr) {
        const char* label = status_to_str(status);
        const size_t len = std::strlen(label);
        uint8_t buf[16] = {0};
        if (len <= sizeof(buf)) {
            std::memcpy(buf, label, len);
            s_pStatusChar->setValue(buf, len);
            if (s_linkConnected) {
                s_pStatusChar->notify();
            }
        }
    }
}

bool constant_time_eq(const uint8_t* a, const uint8_t* b, size_t len) {
    uint8_t diff = 0;
    for (size_t i = 0; i < len; ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

bool decode_hex_mac(const uint8_t* input, size_t inputLen, uint8_t* outMac) {
    if (inputLen != kHmacLen * 2) {
        return false;
    }
    for (size_t i = 0; i < kHmacLen; ++i) {
        const int hi = hex_nibble(static_cast<char>(input[i * 2]));
        const int lo = hex_nibble(static_cast<char>(input[i * 2 + 1]));
        if (hi < 0 || lo < 0) {
            return false;
        }
        outMac[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool compute_expected_hmac(const uint8_t* challenge, size_t challengeLen, uint8_t* outMac) {
    char keyBuf[16] = {0};
    const int keyLen = std::snprintf(keyBuf, sizeof(keyBuf), "%06lu", static_cast<unsigned long>(BLE_PASSKEY));
    if (keyLen <= 0) {
        return false;
    }

    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (mdInfo == nullptr || mbedtls_md_setup(&ctx, mdInfo, 1) != 0) {
        mbedtls_md_free(&ctx);
        return false;
    }

    const int rcStart = mbedtls_md_hmac_starts(&ctx, reinterpret_cast<const uint8_t*>(keyBuf), static_cast<size_t>(keyLen));
    const int rcUpdate = mbedtls_md_hmac_update(&ctx, challenge, challengeLen);
    const int rcFinish = mbedtls_md_hmac_finish(&ctx, outMac);
    mbedtls_md_free(&ctx);
    return rcStart == 0 && rcUpdate == 0 && rcFinish == 0;
}

bool verify_auth_payload(const uint8_t* data, size_t len, const uint8_t* challenge) {
    uint8_t providedMac[kHmacLen] = {0};
    if (len == kHmacLen) {
        std::memcpy(providedMac, data, kHmacLen);
    } else if (!decode_hex_mac(data, len, providedMac)) {
        return false;
    }

    uint8_t expectedMac[kHmacLen] = {0};
    if (!compute_expected_hmac(challenge, kChallengeLen, expectedMac)) {
        return false;
    }
    return constant_time_eq(providedMac, expectedMac, kHmacLen);
}

void reject_active_client() {
    s_hmacVerified = false;
    s_status = BLE_REJECTED;
    s_rejectedTick = xTaskGetTickCount();
    s_pendingDisconnect = true;
    update_status_char(BLE_REJECTED);
}

void sync_proximity_fsm(bool isAuthenticated) {
    if (!s_wasAuthenticated && isAuthenticated) {
        alarm_fsm_set_state(STATE_DISARMED);
    } else if (s_wasAuthenticated && !isAuthenticated) {
        if (alarm_fsm_get_state() == STATE_DISARMED) {
            alarm_fsm_set_state(STATE_ARMING);
        }
    }
    s_wasAuthenticated = isAuthenticated;
    power_mgmt_update(alarm_fsm_get_state());
}

class AuthServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) override {
        if (s_bleMutex != nullptr && xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
            return;
        }

        s_connId = pServer->getConnId();
        s_linkConnected = true;
        s_linkEncrypted = false;
        s_hmacVerified = false;
        s_pendingDisconnect = false;
        s_pendingRestartAdv = false;
        s_connectTick = xTaskGetTickCount();
        s_status = BLE_DISCONNECTED;

        esp_fill_random(s_challenge, kChallengeLen);
        if (s_pChallengeChar != nullptr) {
            s_pChallengeChar->setValue(s_challenge, kChallengeLen);
        }
        update_status_char(s_status);

        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }

    void onDisconnect(BLEServer* pServer) override {
        (void)pServer;
        if (s_bleMutex != nullptr && xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
            return;
        }

        s_linkConnected = false;
        s_linkEncrypted = false;
        s_hmacVerified = false;
        s_pendingDisconnect = false;
        s_pendingRestartAdv = true;
        if (s_status != BLE_REJECTED) {
            s_status = BLE_DISCONNECTED;
        }

        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }
};

class AuthResponseCallbacks : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* pCharacteristic) override {
        const uint8_t* data = pCharacteristic->getData();
        const size_t len = pCharacteristic->getLength();

        if (s_bleMutex != nullptr && xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
            return;
        }

        if (!s_linkConnected || !s_linkEncrypted || data == nullptr || !verify_auth_payload(data, len, s_challenge)) {
            reject_active_client();
        } else {
            s_hmacVerified = true;
            s_status = BLE_CONNECTED;
            update_status_char(BLE_CONNECTED);
        }

        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }
};

class AuthSecurityCallbacks : public BLESecurityCallbacks {
    uint32_t onPassKeyRequest() override {
        return static_cast<uint32_t>(BLE_PASSKEY);
    }

    void onPassKeyNotify(uint32_t pass_key) override {
        (void)pass_key;
    }

    bool onConfirmPIN(uint32_t pass_key) override {
        return pass_key == static_cast<uint32_t>(BLE_PASSKEY);
    }

    bool onSecurityRequest() override {
        return true;
    }

    void onAuthenticationComplete(esp_ble_auth_cmpl_t cmpl) override {
        if (s_bleMutex != nullptr && xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
            return;
        }

        if (cmpl.success) {
            s_linkEncrypted = true;
        } else {
            reject_active_client();
        }

        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }
};

}

void ble_auth_init() {
    if (s_bleMutex == nullptr) {
        s_bleMutex = xSemaphoreCreateMutex();
    }

    BLEDevice::init(kDeviceName);
    BLEDevice::setEncryptionLevel(ESP_BLE_SEC_ENCRYPT_MITM);
    BLEDevice::setSecurityCallbacks(new AuthSecurityCallbacks());

    uint32_t staticPasskey = static_cast<uint32_t>(BLE_PASSKEY);
    esp_ble_gap_set_security_param(ESP_BLE_SM_SET_STATIC_PASSKEY, &staticPasskey, sizeof(uint32_t));

    BLESecurity* pSecurity = new BLESecurity();
    pSecurity->setAuthenticationMode(ESP_LE_AUTH_REQ_SC_MITM_BOND);
    pSecurity->setCapability(ESP_IO_CAP_OUT);
    pSecurity->setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
    pSecurity->setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);

    s_pServer = BLEDevice::createServer();
    s_pServer->setCallbacks(new AuthServerCallbacks());

    BLEService* pService = s_pServer->createService(kAuthServiceUuid);

    s_pChallengeChar = pService->createCharacteristic(
        kChallengeCharUuid,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    s_pChallengeChar->setAccessPermissions(ESP_GATT_PERM_READ_ENCRYPTED);
    s_pChallengeChar->addDescriptor(new BLE2902());

    BLECharacteristic* pAuthResponseChar = pService->createCharacteristic(
        kAuthResponseCharUuid,
        BLECharacteristic::PROPERTY_WRITE
    );
    pAuthResponseChar->setAccessPermissions(ESP_GATT_PERM_WRITE_ENCRYPTED);
    pAuthResponseChar->setCallbacks(new AuthResponseCallbacks());

    s_pStatusChar = pService->createCharacteristic(
        kAuthStatusCharUuid,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    s_pStatusChar->addDescriptor(new BLE2902());
    update_status_char(BLE_DISCONNECTED);

    pService->start();

    BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(kAuthServiceUuid);
    pAdvertising->setScanResponse(true);
    pAdvertising->setMinPreferred(0x06);
    pAdvertising->setMinPreferred(0x12);
    BLEDevice::startAdvertising();
}

void ble_auth_task(void* pvParameters) {
    (void)pvParameters;

    for (;;) {
        bool doDisconnect = false;
        bool doRestartAdv = false;
        bool isAuthenticated = false;
        uint16_t connId = 0;

        if (s_bleMutex == nullptr || xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            const TickType_t now = xTaskGetTickCount();

            if (s_linkConnected && !s_hmacVerified &&
                (now - s_connectTick) >= pdMS_TO_TICKS(kAuthTimeoutMs)) {
                reject_active_client();
            }

            if (!s_linkConnected && s_status == BLE_REJECTED &&
                (now - s_rejectedTick) >= pdMS_TO_TICKS(kRejectedHoldMs)) {
                s_status = BLE_DISCONNECTED;
                update_status_char(BLE_DISCONNECTED);
            }

            if (s_pendingDisconnect) {
                doDisconnect = true;
                connId = s_connId;
                s_pendingDisconnect = false;
            }

            if (s_pendingRestartAdv) {
                doRestartAdv = true;
                s_pendingRestartAdv = false;
            }

            isAuthenticated = (s_status == BLE_CONNECTED && s_linkConnected && s_linkEncrypted && s_hmacVerified);

            if (s_bleMutex != nullptr) {
                xSemaphoreGive(s_bleMutex);
            }
        }

        if (doDisconnect && s_pServer != nullptr) {
            s_pServer->disconnect(connId);
        }
        if (doRestartAdv) {
            BLEDevice::startAdvertising();
        }

        sync_proximity_fsm(isAuthenticated);

        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

BleKeyStatus ble_auth_get_status() {
    BleKeyStatus status = BLE_DISCONNECTED;
    if (s_bleMutex == nullptr || xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        status = s_status;
        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }
    return status;
}

bool ble_auth_is_key_connected() {
    bool connected = false;
    if (s_bleMutex == nullptr || xSemaphoreTake(s_bleMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        connected = (s_status == BLE_CONNECTED && s_linkConnected && s_linkEncrypted && s_hmacVerified);
        if (s_bleMutex != nullptr) {
            xSemaphoreGive(s_bleMutex);
        }
    }
    return connected;
}
