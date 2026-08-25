/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_CONFIG_H
#define IPMIFAND_CONFIG_H

#include "curve.h"
#include "profile.h"

typedef enum {
    SOURCE_NONE = 0,
    SOURCE_CMD,
    SOURCE_DISK,
    SOURCE_IPMI,
} sensor_source_t;

typedef struct {
    int interval;
    int pwm_min;
    int pwm_max;
    sensor_source_t source;
    int source_configured;
    char *sensor_cmd;
    char *fan_cmd;
    char *devices;
    int expected_disks;
    int expected_readings;
    curve_t curve;
} sensor_config_t;

typedef struct {
    int tick;
    int command_timeout;
    int startup_timeout;
    int startup_poll;
    int startup_valid_samples;
    int pwm_floor;
    int down_hysteresis;
    int down_delay;
    int expected_fans;
    int fan_min_rpm;
    int rpm_interval;
    char *ipmi_device;
    int restore_on_exit;
    int restore_on_exit_configured;
    char *restore_cmd;
    control_profile_t profile;
    sensor_config_t cpu;
    sensor_config_t disk;
} config_t;

int config_load(config_t *cfg, const char *path);
void config_free(config_t *cfg);

#endif
