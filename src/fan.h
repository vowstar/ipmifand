/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_FAN_H
#define IPMIFAND_FAN_H

#include <signal.h>

#include "profile.h"

/* Load local-IPMI kernel modules for a built-in local controller. */
void fan_prepare_local_ipmi(int timeout_sec, int dry_run);

/* Wait for the local IPMI character device and a responsive BMC. */
int fan_wait_ready(const char *device, int startup_timeout,
                   int command_timeout, int dry_run,
                   const volatile sig_atomic_t *stop);

/*
 * Built-in local-IPMI safety operations. Duty is a percentage, strictly
 * 0..100. The selected profile backend owns vendor framing and readback.
 */
int fan_apply_pwm(profile_backend_t backend, int duty, int timeout_sec,
                  int dry_run);
int fan_verify_state(profile_backend_t backend, int expected_duty,
                     int timeout_sec, int dry_run);
int fan_force_full(profile_backend_t backend, int timeout_sec, int dry_run);

/* Require exactly expected_fans healthy RPM readings at or above min_rpm. */
int fan_check_rpm(int expected_fans, int min_rpm, int timeout_sec,
                  int dry_run);
int fan_validate_rpm_output(char *output, int expected_fans, int min_rpm);

/* Command-template path used by the Supermicro X10DRC profile and v0.2. */
int fan_template_set(const char *cmd_template, int pwm, int timeout_sec,
                     int dry_run);
int fan_template_run(const char *command, int timeout_sec, int dry_run);

#endif
