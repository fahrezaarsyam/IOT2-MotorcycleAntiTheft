#include "alarm_fsm.h"
#include "sensor_sw420.h"
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/timers.h>

static SemaphoreHandle_t stateMutex = nullptr;
static TimerHandle_t armTimer = nullptr; // 1s periodic countdown for auto-arm
static TimerHandle_t hitWindowTimer =
    nullptr; // 3s one-shot window to filter false hits

static SystemState currentState = STATE_DISARMED;
static int hitCount = 0;
static int armCountdown = 0;

// Fires every 1s while ARMING until countdown hits 0
static void arm_timer_cb(TimerHandle_t xTimer) {
  (void)xTimer;

  SystemState prevState = STATE_DISARMED;
  bool armedNow = false;
  bool stopTimer = false;
  bool logTick = false;
  int remaining = 0;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    if (currentState == STATE_ARMING) {
      if (armCountdown > 0) {
        armCountdown--;
      }
      remaining = armCountdown;

      if (armCountdown == 0) {
        prevState = currentState;
        currentState = STATE_ARMED;
        armedNow = true;
        stopTimer = true;
      } else {
        logTick = true;
      }
    } else {
      stopTimer = true;
    }
    xSemaphoreGive(stateMutex);
  }

  // Use 0 block time inside timer callbacks and log after releasing mutex
  if (stopTimer && armTimer != nullptr) {
    xTimerStop(armTimer, 0);
  }

  if (armedNow) {
    Serial.printf("[FSM] State: %s -> %s\n", alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ARMED));
  } else if (logTick) {
    Serial.printf("[FSM] Arming countdown: %ds\n", remaining);
  }
}

// Clears hit counter if fewer than 5 hits happened within 3s
static void hit_window_timer_cb(TimerHandle_t xTimer) {
  (void)xTimer;

  SystemState prevState = STATE_DISARMED;
  bool returnedToArmed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    hitCount = 0;
    if (currentState == STATE_WARNING) {
      prevState = currentState;
      currentState = STATE_ARMED;
      returnedToArmed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (returnedToArmed) {
    Serial.printf("[FSM] Hit window expired, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ARMED));
  }
}

const char *alarm_fsm_state_to_str(SystemState state) {
  switch (state) {
  case STATE_DISARMED:
    return "DISARMED";
  case STATE_ARMING:
    return "ARMING";
  case STATE_ARMED:
    return "ARMED";
  case STATE_WARNING:
    return "WARNING";
  case STATE_ALARM:
    return "ALARM";
  default:
    return "UNKNOWN";
  }
}

void alarm_fsm_init() {
  if (stateMutex == nullptr) {
    stateMutex = xSemaphoreCreateMutex();
  }

  if (stateMutex == nullptr) {
    Serial.println("[FSM] Error: failed to create state mutex");
    return;
  }

  if (armTimer == nullptr) {
    armTimer = xTimerCreate("ArmTimer", pdMS_TO_TICKS(1000), pdTRUE, nullptr,
                            arm_timer_cb);
    if (armTimer == nullptr) {
      Serial.println("[FSM] Error: failed to create arm timer");
    }
  }

  if (hitWindowTimer == nullptr) {
    hitWindowTimer =
        xTimerCreate("HitWindowTimer", pdMS_TO_TICKS(HIT_WINDOW_MS), pdFALSE,
                     nullptr, hit_window_timer_cb);
    if (hitWindowTimer == nullptr) {
      Serial.println("[FSM] Error: failed to create hit window timer");
    }
  }

  if (xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    currentState = STATE_DISARMED;
    hitCount = 0;
    armCountdown = 0;
    xSemaphoreGive(stateMutex);
  }

  Serial.printf("[FSM] Initialized in state: %s\n",
                alarm_fsm_state_to_str(STATE_DISARMED));
}

// Consumes SW-420 hit events pushed from the ISR queue
void alarm_fsm_task(void *pvParameters) {
  QueueHandle_t vibQueue = static_cast<QueueHandle_t>(pvParameters);
  uint8_t hitPayload[8];

  for (;;) {
    if (vibQueue == nullptr) {
      vibQueue = sensor_sw420_get_queue();
    }

    if (vibQueue != nullptr) {
      if (xQueueReceive(vibQueue, hitPayload, pdMS_TO_TICKS(100)) == pdTRUE) {
        alarm_fsm_on_vibration_hit();
      }
    } else {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
}

SystemState alarm_fsm_get_state() {
  SystemState state = STATE_DISARMED;
  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    state = currentState;
    xSemaphoreGive(stateMutex);
  }
  return state;
}

void alarm_fsm_set_state(SystemState newState) {
  SystemState prevState = STATE_DISARMED;
  bool changed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    prevState = currentState;
    if (currentState != newState) {
      currentState = newState;
      changed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  // Log outside the mutex so slow Serial I/O doesn't block other tasks
  if (changed) {
    Serial.printf("[FSM] State: %s -> %s\n", alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(newState));
  }
}

int alarm_fsm_get_hit_count() {
  int count = 0;
  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    count = hitCount;
    xSemaphoreGive(stateMutex);
  }
  return count;
}

void alarm_fsm_set_hit_count(int count) {
  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    hitCount = (count < 0) ? 0 : count;
    xSemaphoreGive(stateMutex);
  }
}

int alarm_fsm_get_arm_countdown() {
  int seconds = 0;
  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    seconds = armCountdown;
    xSemaphoreGive(stateMutex);
  }
  return seconds;
}

void alarm_fsm_set_arm_countdown(int seconds) {
  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    armCountdown = (seconds < 0) ? 0 : seconds;
    xSemaphoreGive(stateMutex);
  }
}

// Disarm immediately when the authorized BLE key connects
void alarm_fsm_on_ble_connected() {
  SystemState prevState = STATE_DISARMED;
  bool changed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    prevState = currentState;
    hitCount = 0;
    armCountdown = 0;
    if (currentState != STATE_DISARMED) {
      currentState = STATE_DISARMED;
      changed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (armTimer != nullptr) {
    xTimerStop(armTimer, pdMS_TO_TICKS(10));
  }
  if (hitWindowTimer != nullptr) {
    xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
  }

  if (changed) {
    Serial.printf("[FSM] BLE connected, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_DISARMED));
  }
}

// Start the 30s auto-arm countdown when the BLE key leaves range
void alarm_fsm_on_ble_disconnected() {
  SystemState prevState = STATE_DISARMED;
  bool started = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    if (currentState == STATE_DISARMED) {
      prevState = currentState;
      armCountdown = AUTO_ARM_DURATION_SEC;
      currentState = STATE_ARMING;
      started = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (started) {
    if (armTimer != nullptr) {
      xTimerReset(armTimer, pdMS_TO_TICKS(10));
    }
    Serial.printf("[FSM] BLE disconnected, State: %s -> %s (%ds)\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ARMING), AUTO_ARM_DURATION_SEC);
  }
}

// Track SW-420 hits while armed: 1st hit -> WARNING, 5th hit in 3s -> ALARM
void alarm_fsm_on_vibration_hit() {
  SystemState prevState = STATE_DISARMED;
  SystemState nextState = STATE_DISARMED;
  bool active = false;
  bool changed = false;
  bool startWindow = false;
  bool stopWindow = false;
  int hits = 0;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    if (currentState == STATE_ARMED || currentState == STATE_WARNING) {
      active = true;
      hitCount++;
      hits = hitCount;
      prevState = currentState;
      nextState = currentState;

      if (hits == 1) {
        currentState = STATE_WARNING;
        nextState = STATE_WARNING;
        startWindow = true;
        changed = (prevState != nextState);
      } else if (hits >= ALARM_HIT_THRESHOLD) {
        currentState = STATE_ALARM;
        nextState = STATE_ALARM;
        stopWindow = true;
        changed = (prevState != nextState);
      }
    }
    xSemaphoreGive(stateMutex);
  }

  if (startWindow && hitWindowTimer != nullptr) {
    xTimerReset(hitWindowTimer, pdMS_TO_TICKS(10));
  }
  if (stopWindow && hitWindowTimer != nullptr) {
    xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
  }

  if (active) {
    Serial.printf("[FSM] Vibration hit %d/%d\n", hits, ALARM_HIT_THRESHOLD);
  }
  if (changed) {
    Serial.printf("[FSM] State: %s -> %s\n", alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(nextState));
  }
}

// Mute siren and drop back to ARMED (triggered from Blynk V5)
void alarm_fsm_silence_alarm() {
  SystemState prevState = STATE_DISARMED;
  bool silenced = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    if (currentState == STATE_ALARM || currentState == STATE_WARNING) {
      prevState = currentState;
      hitCount = 0;
      currentState = STATE_ARMED;
      silenced = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (silenced) {
    if (hitWindowTimer != nullptr) {
      xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
    }
    Serial.printf("[FSM] Alarm silenced, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ARMED));
  }
}

// Sound siren immediately from remote dashboard (Blynk V6 = 1)
void alarm_fsm_trigger_alarm() {
  SystemState prevState = STATE_DISARMED;
  bool changed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    prevState = currentState;
    armCountdown = 0;
    if (currentState != STATE_ALARM) {
      currentState = STATE_ALARM;
      changed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (armTimer != nullptr) {
    xTimerStop(armTimer, pdMS_TO_TICKS(10));
  }
  if (hitWindowTimer != nullptr) {
    xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
  }

  if (changed) {
    Serial.printf("[FSM] Manual alarm, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ALARM));
  }
}

// Skip countdown and arm immediately (Blynk V6 = 1)
void alarm_fsm_force_arm() {
  SystemState prevState = STATE_DISARMED;
  bool changed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    prevState = currentState;
    hitCount = 0;
    armCountdown = 0;
    if (currentState != STATE_ARMED) {
      currentState = STATE_ARMED;
      changed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (armTimer != nullptr) {
    xTimerStop(armTimer, pdMS_TO_TICKS(10));
  }
  if (hitWindowTimer != nullptr) {
    xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
  }

  if (changed) {
    Serial.printf("[FSM] Force arm, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_ARMED));
  }
}

// Disarm immediately regardless of BLE key status (Blynk V6 = 0)
void alarm_fsm_force_disarm() {
  SystemState prevState = STATE_DISARMED;
  bool changed = false;

  if (stateMutex != nullptr &&
      xSemaphoreTake(stateMutex, portMAX_DELAY) == pdTRUE) {
    prevState = currentState;
    hitCount = 0;
    armCountdown = 0;
    if (currentState != STATE_DISARMED) {
      currentState = STATE_DISARMED;
      changed = true;
    }
    xSemaphoreGive(stateMutex);
  }

  if (armTimer != nullptr) {
    xTimerStop(armTimer, pdMS_TO_TICKS(10));
  }
  if (hitWindowTimer != nullptr) {
    xTimerStop(hitWindowTimer, pdMS_TO_TICKS(10));
  }

  if (changed) {
    Serial.printf("[FSM] Force disarm, State: %s -> %s\n",
                  alarm_fsm_state_to_str(prevState),
                  alarm_fsm_state_to_str(STATE_DISARMED));
  }
}
