/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "cpu_temp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

static int parse_first_int(const char *s, int *out)
{
    while (*s && !isdigit((unsigned char)*s) && *s != '-') {
        s++;
    }
    if (!*s) {
        return -1;
    }
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

int cpu_temp_max(const char *cmd)
{
    if (!cmd || !*cmd) {
        log_warn("cpu sensor_cmd is empty");
        return -1;
    }

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        log_warn("popen sensor_cmd failed");
        return -1;
    }

    int max = -1;
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;
    while ((n = getline(&line, &cap, fp)) >= 0) {
        int v;
        if (parse_first_int(line, &v) == 0) {
            if (v > max) {
                max = v;
            }
        }
    }
    free(line);
    pclose(fp);
    return max;
}
