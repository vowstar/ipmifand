/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_CONFIG_H
#define IPMIFAND_CONFIG_H

#include "curve.h"

typedef enum {
    SOURCE_NONE = 0,
    SOURCE_CMD,
    SOURCE_DISK,
} sensor_source_t;

typedef struct {
    int interval;
    int pwm_min;
    int pwm_max;
    sensor_source_t source;
    char *sensor_cmd;
    char *fan_cmd;
    curve_t curve;
} zone_config_t;

typedef struct {
    int tick;
    char *restore_cmd;
    int restore_on_exit;
    zone_config_t cpu;
    zone_config_t peri;
} config_t;

int config_load(config_t *cfg, const char *path);
void config_free(config_t *cfg);

#endif
