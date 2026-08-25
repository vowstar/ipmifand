/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_HARDWARE_H
#define IPMIFAND_HARDWARE_H

#include <stddef.h>

#include "profile.h"

int hardware_read_dmi_value(const char *path, char *value, size_t size);
int hardware_identity_matches(control_profile_t profile, const char *vendor,
                              const char *board_name);

#endif
