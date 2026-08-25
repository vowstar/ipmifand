/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_COMMAND_H
#define IPMIFAND_COMMAND_H

#include <stddef.h>

/*
 * Execute argv without a shell, capturing combined stdout/stderr.
 * timeout_sec must be positive.  The child becomes a process-group leader;
 * timeout kills and reaps the entire group.
 *
 * Returns 0 when the child was collected, -1 on a local execution error, or
 * -2 on timeout.  child_status receives the exit code (128 + signal for a
 * signalled child).  Output is always NUL terminated when out_size is nonzero.
 */
int command_capture(char *const argv[], char *out, size_t out_size,
                    int timeout_sec, int *child_status);

/* Execute command through /bin/sh -c with the same timeout semantics. */
int command_shell_capture(const char *command, char *out, size_t out_size,
                          int timeout_sec, int *child_status);

#endif
