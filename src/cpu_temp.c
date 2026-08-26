/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "cpu_temp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command.h"
#include "ipmi.h"
#include "log.h"

#define CPU_OUTPUT_SIZE 16384
#define CPU_SENSOR_MAX 8

static int parse_temperature_line(const char *s, int *out)
{
    while (*s && isspace((unsigned char)*s)) {
        s++;
    }
    if (!*s) {
        return -1;
    }
    char *end = NULL;
    long value = strtol(s, &end, 10);
    while (end && *end && isspace((unsigned char)*end)) {
        end++;
    }
    if (end == s || !end || *end != '\0' || value < 0 || value > 125) {
        return -1;
    }
    *out = (int)value;
    return 0;
}

static int parse_first_int(const char *s, int *out)
{
    while (*s && !isdigit((unsigned char)*s) && *s != '-') {
        s++;
    }
    if (!*s) {
        return -1;
    }
    char *end = NULL;
    long value = strtol(s, &end, 10);
    if (end == s) {
        return -1;
    }
    *out = (int)value;
    return 0;
}

static int parse_ipmi_reading(const char *line, const char *sensor, int *out)
{
    const char *separator = strchr(line, '|');
    if (!separator) {
        return -1;
    }
    const char *name_end = separator;
    while (name_end > line && isspace((unsigned char)name_end[-1])) {
        name_end--;
    }
    const char *name_start = line;
    while (name_start < name_end && isspace((unsigned char)*name_start)) {
        name_start++;
    }
    size_t sensor_length = strlen(sensor);
    if ((size_t)(name_end - name_start) != sensor_length ||
        strncmp(name_start, sensor, sensor_length) != 0) {
        return -1;
    }
    return parse_temperature_line(separator + 1, out);
}

int cpu_temp_parse_local_ipmi(char *output, const char *const sensors[],
                              size_t sensor_count, int *found)
{
    if (found) {
        *found = 0;
    }
    if (!output || !sensors || sensor_count == 0 ||
        sensor_count > CPU_SENSOR_MAX) {
        return -1;
    }
    int seen[CPU_SENSOR_MAX] = {0};
    int maximum = -1;
    int count = 0;
    char *saveptr = NULL;
    for (char *line = strtok_r(output, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        int value = -1;
        size_t matched = sensor_count;
        for (size_t i = 0; i < sensor_count; i++) {
            if (sensors[i] &&
                parse_ipmi_reading(line, sensors[i], &value) == 0) {
                matched = i;
                break;
            }
        }
        if (matched == sensor_count || seen[matched]) {
            return -1;
        }
        seen[matched] = 1;
        count++;
        if (value > maximum) {
            maximum = value;
        }
    }
    for (size_t i = 0; i < sensor_count; i++) {
        if (!sensors[i] || !seen[i]) {
            return -1;
        }
    }
    if (found) {
        *found = count;
    }
    if ((size_t)count != sensor_count || maximum < 0) {
        return -1;
    }
    return maximum;
}

int cpu_temp_local_ipmi(const char *const sensors[], size_t sensor_count,
                        int timeout_sec, int *found)
{
    if (found) {
        *found = 0;
    }
    if (!sensors || sensor_count == 0 || sensor_count > CPU_SENSOR_MAX) {
        return -1;
    }
    char output[CPU_OUTPUT_SIZE];
    char *args[CPU_SENSOR_MAX + 3] = {"sensor", "reading"};
    for (size_t i = 0; i < sensor_count; i++) {
        if (!sensors[i] || !*sensors[i]) {
            return -1;
        }
        args[i + 2] = (char *)sensors[i];
    }
    args[sensor_count + 2] = NULL;
    if (ipmi_local_capture(args, output, sizeof(output), timeout_sec, 0) != 0) {
        return -1;
    }
    int value = cpu_temp_parse_local_ipmi(output, sensors, sensor_count, found);
    if (value < 0) {
        log_warn("local IPMI CPU sample did not match the profile's exact "
                 "sensor contract");
    }
    return value;
}

int cpu_temp_max(const char *cmd, int expected_readings, int timeout_sec,
                 int *found)
{
    if (found) {
        *found = 0;
    }
    if (!cmd || !*cmd) {
        log_warn("CPU sensor_cmd is empty");
        return -1;
    }

    char output[CPU_OUTPUT_SIZE];
    int status = 0;
    int rc = command_shell_capture(cmd, output, sizeof(output), timeout_sec,
                                   &status);
    if (rc == -2) {
        log_warn("CPU sensor command timed out after %ds", timeout_sec);
        return -1;
    }
    if (rc != 0 || status != 0) {
        log_warn("CPU sensor command failed (status=%d)", status);
        return -1;
    }

    int maximum = -1;
    int count = 0;
    char *saveptr = NULL;
    for (char *line = strtok_r(output, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        int value = -1;
        int parsed = expected_readings > 0
                         ? parse_temperature_line(line, &value)
                         : parse_first_int(line, &value);
        if (parsed == 0 && value > maximum) {
            maximum = value;
        }
        if (value >= 0) {
            count++;
        }
    }
    if (found) {
        *found = count;
    }
    if (maximum < 0 ||
        (expected_readings > 0 && count != expected_readings)) {
        log_warn("CPU sensor sample incomplete: valid=%d expected=%d",
                 count, expected_readings);
        return -1;
    }
    return maximum;
}
