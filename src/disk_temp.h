/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_DISK_TEMP_H
#define IPMIFAND_DISK_TEMP_H

/*
 * Enumerate physical disks under /sys/block and read their
 * temperature via smartctl. Returns the maximum temperature, or -1
 * if no disk reported a temperature.
 */
int disk_temp_max(void);

#endif
