/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_CPU_TEMP_H
#define IPMIFAND_CPU_TEMP_H

/*
 * Run `cmd` and parse one integer per line. Returns the maximum, or
 * -1 if the command failed or produced no integers.
 */
int cpu_temp_max(const char *cmd);

#endif
