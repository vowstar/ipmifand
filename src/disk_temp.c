/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "disk_temp.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command.h"
#include "log.h"

#define SMARTCTL_OUTPUT_SIZE 65536

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static int physical_disk_name(const char *name)
{
    return starts_with(name, "sd") || starts_with(name, "hd") ||
           (starts_with(name, "nvme") && strchr(name, 'n'));
}

static int discover_default_devices(char *devices, size_t size)
{
    DIR *directory = opendir("/sys/block");
    if (!directory) {
        return -1;
    }
    size_t used = 0;
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        if (!physical_disk_name(entry->d_name)) {
            continue;
        }
        int written = snprintf(devices + used, size - used, "%s/dev/%s",
                               count ? " " : "", entry->d_name);
        if (written < 0 || (size_t)written >= size - used) {
            closedir(directory);
            return -1;
        }
        used += (size_t)written;
        count++;
    }
    closedir(directory);
    return count;
}

static int first_int_after(const char *s, int *out)
{
    while (*s && !isdigit((unsigned char)*s) && *s != '-') {
        s++;
    }
    if (!*s) {
        return -1;
    }
    char *end = NULL;
    long value = strtol(s, &end, 10);
    if (end == s || value < 0 || value > 100) {
        return -1;
    }
    *out = (int)value;
    return 0;
}

static int parse_smart_attr_temp(const char *line, int *out)
{
    int id;
    char name[128], flag[64], type[64], updated[64], when_failed[64];
    int value, worst, threshold;
    char raw[256];

    int fields = sscanf(line,
                        " %d %127s %63s %d %d %d %63s %63s %63s %255[^\n]",
                        &id, name, flag, &value, &worst, &threshold,
                        type, updated, when_failed, raw);
    if (fields < 10) {
        return -1;
    }
    if (strcmp(name, "Temperature_Celsius") != 0 &&
        strcmp(name, "Airflow_Temperature_Cel") != 0 &&
        strcmp(name, "Drive_Temperature") != 0 &&
        strcmp(name, "Temperature_Internal") != 0) {
        return -1;
    }
    return first_int_after(raw, out);
}

static int parse_smart_output(char *output)
{
    int maximum = -1;
    char *saveptr = NULL;
    for (char *line = strtok_r(output, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        int temperature = -1;
        if (parse_smart_attr_temp(line, &temperature) == 0) {
            if (temperature > maximum) {
                maximum = temperature;
            }
            continue;
        }
        if (strstr(line, "Current Drive Temperature:") ||
            starts_with(line, "Temperature:") ||
            strstr(line, "Composite Temperature:")) {
            const char *colon = strchr(line, ':');
            if (colon && first_int_after(colon + 1, &temperature) == 0 &&
                temperature > maximum) {
                maximum = temperature;
            }
        }
    }
    return maximum;
}

static int read_one_disk(const char *device, int timeout_sec)
{
    char *output = malloc(SMARTCTL_OUTPUT_SIZE);
    if (!output) {
        return -1;
    }
    char *const argv[] = {"smartctl", "-A", (char *)device, NULL};
    int status = 0;
    int rc = command_capture(argv, output, SMARTCTL_OUTPUT_SIZE, timeout_sec,
                             &status);
    if (rc == -2) {
        log_warn("disk %s: smartctl timed out after %ds", device, timeout_sec);
        free(output);
        return -1;
    }
    if (rc != 0) {
        log_warn("disk %s: could not execute smartctl", device);
        free(output);
        return -1;
    }

    /* smartctl uses a bitmask exit status; useful data may accompany bits. */
    int temperature = parse_smart_output(output);
    if (status != 0) {
        log_warn("disk %s: smartctl status bitmask=0x%x%s", device, status,
                 temperature >= 0 ? ", temperature remains usable" : "");
    }
    free(output);
    if (temperature < 0) {
        log_warn("disk %s: no plausible temperature", device);
        return -1;
    }
    return temperature;
}

int disk_temp_max(const char *devices, int expected_disks, int timeout_sec,
                  int *found)
{
    if (found) {
        *found = 0;
    }
    int require_all = devices && *devices && expected_disks > 0;
    char discovered[8192];
    if (!devices || !*devices) {
        int count = discover_default_devices(discovered, sizeof(discovered));
        if (count <= 0) {
            return -1;
        }
        devices = discovered;
        expected_disks = count;
    }
    if (expected_disks <= 0) {
        return -1;
    }

    char *copy = strdup(devices);
    if (!copy) {
        return -1;
    }
    int maximum = -1;
    int count = 0;
    int failed = 0;
    char *saveptr = NULL;
    for (char *device = strtok_r(copy, " ,\t", &saveptr); device;
         device = strtok_r(NULL, " ,\t", &saveptr)) {
        int temperature = read_one_disk(device, timeout_sec);
        if (temperature < 0) {
            if (require_all) {
                free(copy);
                log_warn("required disk sample failed: %s", device);
                return -1;
            }
            failed = 1;
            continue;
        }
        count++;
        log_dbg("disk %s temp=%dC", device, temperature);
        if (temperature > maximum) {
            maximum = temperature;
        }
    }
    free(copy);
    if (found) {
        *found = count;
    }
    if ((require_all && (failed || count != expected_disks)) || count == 0) {
        log_warn("disk health sample incomplete: valid=%d expected=%d",
                 count, expected_disks);
        return -1;
    }
    return maximum;
}
