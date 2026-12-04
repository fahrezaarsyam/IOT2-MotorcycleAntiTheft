// ALARM_FSM_H
#ifndef ALARM_FSM_H
#define ALARM_FSM_H

#include <Arduino.h>
#include "config.h"

void alarm_fsm_init();
void alarm_fsm_task(void* pvParameters);

SystemState alarm_fsm_get_state();
void alarm_fsm_set_state(SystemState newState);

int alarm_fsm_get_hit_count();
void alarm_fsm_set_hit_count(int count);

int alarm_fsm_get_arm_countdown();
void alarm_fsm_set_arm_countdown(int seconds);

const char* alarm_fsm_state_to_str(SystemState state);

#endif
