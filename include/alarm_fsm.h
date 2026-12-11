// ALARM_FSM_H
#ifndef ALARM_FSM_H
#define ALARM_FSM_H

#include <Arduino.h>
#include "config.h"

void alarm_fsm_init();
void alarm_fsm_task(void* pvParameters);

// Thread-safe state and counter accessors
SystemState alarm_fsm_get_state();
void alarm_fsm_set_state(SystemState newState);

int alarm_fsm_get_hit_count();
void alarm_fsm_set_hit_count(int count);

int alarm_fsm_get_arm_countdown();
void alarm_fsm_set_arm_countdown(int seconds);

// Event triggers called by BLE, SW-420 task, and Blynk handlers
void alarm_fsm_on_ble_connected();
void alarm_fsm_on_ble_disconnected();
void alarm_fsm_on_vibration_hit();
void alarm_fsm_silence_alarm();  // Blynk V5
void alarm_fsm_trigger_alarm();  // Blynk V6 = 1 (Sound Alarm)
void alarm_fsm_force_arm();
void alarm_fsm_force_disarm();

const char* alarm_fsm_state_to_str(SystemState state);

#endif
