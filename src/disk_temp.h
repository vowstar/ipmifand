/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_DISK_TEMP_H
#define IPMIFAND_DISK_TEMP_H

/*
 * Read every whitespace/comma-separated device in devices via smartctl.
 * All expected_disks must report a plausible temperature (0..100C).
 * Returns the maximum temperature, or -1 if any disk is missing, times out,
 * or has no temperature.  found receives the number with valid readings.
 */
int disk_temp_max(const char *devices, int expected_disks, int timeout_sec,
                  int *found);

#endif
