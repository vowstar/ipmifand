/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "fan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

int fan_set_pwm(const char *cmd_template, int pwm, int dry_run)
{
    if (!cmd_template || !*cmd_template) {
        log_warn("fan cmd template is empty");
        return -1;
    }
    if (!strstr(cmd_template, "%02x") && !strstr(cmd_template, "%x") &&
        !strstr(cmd_template, "%d")) {
        log_warn("fan cmd template has no PWM placeholder: %s", cmd_template);
        return -1;
    }

    char cmd[1024];
    int n = snprintf(cmd, sizeof(cmd), cmd_template, pwm);
    if (n < 0 || (size_t)n >= sizeof(cmd)) {
        log_warn("fan cmd too long");
        return -1;
    }

    return fan_run(cmd, dry_run);
}

int fan_run(const char *cmd, int dry_run)
{
    if (!cmd || !*cmd) {
        return -1;
    }
    log_dbg("exec: %s", cmd);
    if (dry_run) {
        log_info("[dry-run] %s", cmd);
        return 0;
    }
    int rc = system(cmd);
    if (rc != 0) {
        log_warn("command exited %d: %s", rc, cmd);
        return -1;
    }
    return 0;
}
