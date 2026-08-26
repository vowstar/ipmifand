/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "profile.h"

#include <stddef.h>
#include <strings.h>

static const profile_descriptor_t profiles[] = {
    {
        .id = PROFILE_V0_2_COMPAT,
        .name = "v0.2_compat",
        .expected_board_vendor = NULL,
        .expected_board_name = NULL,
        .backend = PROFILE_BACKEND_COMMAND_TEMPLATE,
        .duty_max = 255,
        .minimum_safe_duty = 0,
        .minimum_command_timeout = 0,
        .maximum_command_timeout = 0,
        .cleanup_command_timeout = 0,
        .decrease_settle_seconds = 0,
        .required_fan_readings = 0,
        .cpu_sensor_count = 0,
        .selectable = 0,
    },
    {
        .id = PROFILE_SUPERMICRO_X10DRC,
        .name = "supermicro_x10drc",
        .expected_board_vendor = "Supermicro",
        .expected_board_name = "X10DRC",
        .backend = PROFILE_BACKEND_COMMAND_TEMPLATE,
        .duty_max = 255,
        .minimum_safe_duty = 0,
        .minimum_command_timeout = 0,
        .maximum_command_timeout = 0,
        .cleanup_command_timeout = 0,
        .decrease_settle_seconds = 0,
        .required_fan_readings = 0,
        .cpu_sensor_count = 0,
        .selectable = 1,
    },
    {
        .id = PROFILE_SUPERMICRO_X10DRU_I_PLUS,
        .name = "supermicro_x10dru-i+",
        .expected_board_vendor = "Supermicro",
        .expected_board_name = "X10DRU-i+",
        .backend = PROFILE_BACKEND_X10DRU_I_PLUS,
        .duty_max = 100,
        .minimum_safe_duty = 0,
        .minimum_command_timeout = 0,
        .maximum_command_timeout = 0,
        .cleanup_command_timeout = 4,
        .decrease_settle_seconds = 5,
        .required_fan_readings = 0,
        .cpu_sensors = {"CPU1 Temp", "CPU2 Temp"},
        .cpu_sensor_count = 2,
        .selectable = 1,
    },
    {
        .id = PROFILE_ASROCKRACK_X570D4U_2L2T,
        .name = "asrockrack_x570d4u-2l2t",
        .expected_board_vendor = "ASRockRack",
        .expected_board_name = "X570D4U-2L2T",
        .backend = PROFILE_BACKEND_X570D4U_2L2T,
        .duty_max = 100,
        .minimum_safe_duty = 50,
        .minimum_command_timeout = 10,
        .maximum_command_timeout = 10,
        .cleanup_command_timeout = 10,
        .decrease_settle_seconds = 10,
        .required_fan_readings = 6,
        .cpu_sensors = {"CPU Temp", NULL},
        .cpu_sensor_count = 1,
        .selectable = 1,
    },
};

const profile_descriptor_t *profile_descriptor(control_profile_t profile)
{
    for (size_t i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++) {
        if (profiles[i].id == profile) {
            return &profiles[i];
        }
    }
    return NULL;
}

static int parse_name(const char *name, int selectable_only,
                      control_profile_t *profile)
{
    if (!name || !profile) {
        return -1;
    }
    for (size_t i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++) {
        if ((!selectable_only || profiles[i].selectable) &&
            !strcasecmp(name, profiles[i].name)) {
            *profile = profiles[i].id;
            return 0;
        }
    }
    return -1;
}

int profile_parse_config(const char *name, control_profile_t *profile)
{
    return parse_name(name, 1, profile);
}

int profile_parse_runtime(const char *name, control_profile_t *profile)
{
    return parse_name(name, 0, profile);
}
