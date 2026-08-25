/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "ipmi.h"

#include <stdio.h>

#include "command.h"
#include "log.h"

#define IPMI_MAX_ARGS 24

int ipmi_local_capture(char *const args[], char *output, size_t output_size,
                       int timeout_sec, int dry_run)
{
    if (!args || !args[0] || timeout_sec <= 0 ||
        (output_size > 0 && !output)) {
        return -1;
    }
    char *argv[IPMI_MAX_ARGS] = {
        "ipmitool", "-I", "open", "-d", "0",
    };
    size_t count = 5;
    for (size_t i = 0; args[i]; i++) {
        if (count + 1 >= IPMI_MAX_ARGS) {
            log_err("local IPMI command has too many arguments");
            return -1;
        }
        argv[count++] = args[i];
    }
    argv[count] = NULL;

    if (dry_run) {
        char rendered[512] = "";
        size_t used = 0;
        for (size_t i = 0; argv[i]; i++) {
            int written = snprintf(rendered + used, sizeof(rendered) - used,
                                   "%s%s", i ? " " : "", argv[i]);
            if (written < 0 || (size_t)written >= sizeof(rendered) - used) {
                log_err("local IPMI command is too long to display");
                return -1;
            }
            used += (size_t)written;
        }
        log_info("[dry-run] %s", rendered);
        if (output_size > 0) {
            output[0] = '\0';
        }
        return 0;
    }

    int status = 0;
    int rc = command_capture(argv, output, output_size, timeout_sec, &status);
    if (rc == -2) {
        log_warn("local IPMI command timed out after %ds", timeout_sec);
        return -1;
    }
    if (rc != 0 || status != 0) {
        log_warn("local IPMI command failed (status=%d): %s", status,
                 output_size > 0 && output && output[0] ? output :
                 "no output");
        return -1;
    }
    return 0;
}
