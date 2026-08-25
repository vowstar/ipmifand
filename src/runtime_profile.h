/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_RUNTIME_PROFILE_H
#define IPMIFAND_RUNTIME_PROFILE_H

#include "profile.h"

/* Bind systemd cleanup to the profile of the process that actually ran. */
int runtime_profile_record(const char *directory, control_profile_t profile);
int runtime_profile_read(const char *directory, control_profile_t *profile);
int runtime_profile_clear(const char *directory);

#endif
