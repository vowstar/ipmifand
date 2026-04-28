/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_FAN_H
#define IPMIFAND_FAN_H

/*
 * Substitute %02x in `cmd_template` with `pwm` (0..255), then run it
 * via system(). When `dry_run` is true, only log the resolved
 * command. Returns 0 on success.
 */
int fan_set_pwm(const char *cmd_template, int pwm, int dry_run);

/*
 * Run `cmd` via system(). When `dry_run` is true, only log the
 * command. Returns 0 on success.
 */
int fan_run(const char *cmd, int dry_run);

#endif
