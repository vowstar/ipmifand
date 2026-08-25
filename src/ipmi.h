/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_IPMI_H
#define IPMIFAND_IPMI_H

#include <stddef.h>

#define IPMIFAND_LOCAL_IPMI_DEVICE "/dev/ipmi0"

/* Run fixed local-KCS ipmitool arguments through /dev/ipmi0. */
int ipmi_local_capture(char *const args[], char *output, size_t output_size,
                       int timeout_sec, int dry_run);

#endif
