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
        .selectable = 0,
    },
    {
        .id = PROFILE_SUPERMICRO_X10DRC,
        .name = "supermicro_x10drc",
        .expected_board_vendor = "Supermicro",
        .expected_board_name = "X10DRC",
        .backend = PROFILE_BACKEND_COMMAND_TEMPLATE,
        .duty_max = 255,
        .selectable = 1,
    },
    {
        .id = PROFILE_SUPERMICRO_X10DRU_I_PLUS,
        .name = "supermicro_x10dru-i+",
        .expected_board_vendor = "Supermicro",
        .expected_board_name = "X10DRU-i+",
        .backend = PROFILE_BACKEND_X10DRU_I_PLUS,
        .duty_max = 100,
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
