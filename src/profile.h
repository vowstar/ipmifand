/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_PROFILE_H
#define IPMIFAND_PROFILE_H

#include <stddef.h>

#define PROFILE_MAX_CPU_SENSORS 2

typedef enum {
    PROFILE_V0_2_COMPAT = 0,
    PROFILE_SUPERMICRO_X10DRC,
    PROFILE_SUPERMICRO_X10DRU_I_PLUS,
    PROFILE_ASROCKRACK_X570D4U_2L2T,
} control_profile_t;

typedef enum {
    PROFILE_BACKEND_COMMAND_TEMPLATE = 0,
    PROFILE_BACKEND_X10DRU_I_PLUS,
    PROFILE_BACKEND_X570D4U_2L2T,
} profile_backend_t;

typedef struct {
    control_profile_t id;
    const char *name;
    const char *expected_board_vendor;
    const char *expected_board_name;
    profile_backend_t backend;
    int duty_max;
    int minimum_safe_duty;
    int minimum_command_timeout;
    int maximum_command_timeout;
    int cleanup_command_timeout;
    int decrease_settle_seconds;
    int required_fan_readings;
    const char *cpu_sensors[PROFILE_MAX_CPU_SENSORS];
    size_t cpu_sensor_count;
    int selectable;
} profile_descriptor_t;

const profile_descriptor_t *profile_descriptor(control_profile_t profile);
int profile_parse_config(const char *name, control_profile_t *profile);
int profile_parse_runtime(const char *name, control_profile_t *profile);

#endif
