/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_CPU_TEMP_H
#define IPMIFAND_CPU_TEMP_H

/*
 * Run cmd with a bounded shell process group and parse one integer per line.
 * Returns the maximum plausible temperature (0..125C), or -1 on any command,
 * timeout, parsing, or range failure.
 */
int cpu_temp_max(const char *cmd, int expected_readings, int timeout_sec,
                 int *found);

/* Read the two X10DRU-i+ CPU sensors through local IPMI device 0. */
int cpu_temp_local_ipmi(int timeout_sec, int *found);

/* Parse exact CPU1/CPU2 output from ipmitool sensor reading. */
int cpu_temp_parse_local_ipmi(char *output, int *found);

#endif
