/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "disk_temp.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "log.h"

#define SMARTCTL_OUTPUT_BUF 65536

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static int is_real_disk_name(const char *name)
{
    /*
     * Match physical block devices, not loop/dm/md/zram/sr partitions.
     */
    if (starts_with(name, "sd")) {
        return 1;
    }
    if (starts_with(name, "hd")) {
        return 1;
    }
    if (starts_with(name, "nvme")) {
        return strchr(name, 'n') != NULL;
    }
    return 0;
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
    long v = strtol(s, &end, 10);
    if (end == s) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

static int parse_smart_attr_temp(const char *line, int *out)
{
    int id;
    char name[128], flag[64], type[64], updated[64], when_failed[64];
    int value, worst, thresh;
    char raw[256];

    int n = sscanf(line,
                   " %d %127s %63s %d %d %d %63s %63s %63s %255[^\n]",
                   &id, name, flag, &value, &worst, &thresh,
                   type, updated, when_failed, raw);
    if (n < 10) {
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

static int run_smartctl(const char *dev, char *out, size_t out_size)
{
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        execlp("smartctl", "smartctl", "-A", dev, (char *)NULL);
        _exit(127);
    }

    close(pipefd[1]);
    size_t total = 0;
    while (total + 1 < out_size) {
        ssize_t r = read(pipefd[0], out + total, out_size - total - 1);
        if (r <= 0) {
            break;
        }
        total += (size_t)r;
    }
    out[total] = '\0';
    close(pipefd[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int parse_smart_output(const char *output)
{
    int temp = -1;

    char *copy = strdup(output);
    if (!copy) {
        return -1;
    }

    char *saveptr = NULL;
    for (char *line = strtok_r(copy, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        int t;
        if (parse_smart_attr_temp(line, &t) == 0 && t >= 0) {
            if (t > temp) {
                temp = t;
            }
            continue;
        }
        if (strstr(line, "Current Drive Temperature:") ||
            starts_with(line, "Temperature:") ||
            strstr(line, "Composite Temperature:")) {
            const char *colon = strchr(line, ':');
            if (colon && first_int_after(colon + 1, &t) == 0 && t > temp) {
                temp = t;
            }
        }
    }

    free(copy);
    return temp;
}

int disk_temp_max(void)
{
    DIR *d = opendir("/sys/block");
    if (!d) {
        log_warn("opendir /sys/block: %s", strerror(errno));
        return -1;
    }

    int max = -1;
    struct dirent *ent;
    char *buf = malloc(SMARTCTL_OUTPUT_BUF);
    if (!buf) {
        closedir(d);
        return -1;
    }

    while ((ent = readdir(d)) != NULL) {
        const char *name = ent->d_name;
        if (name[0] == '.' || !is_real_disk_name(name)) {
            continue;
        }
        char dev[512];
        snprintf(dev, sizeof(dev), "/dev/%s", name);

        if (run_smartctl(dev, buf, SMARTCTL_OUTPUT_BUF) < 0) {
            continue;
        }
        int t = parse_smart_output(buf);
        log_dbg("disk %s temp=%d", name, t);
        if (t > max) {
            max = t;
        }
    }

    free(buf);
    closedir(d);
    return max;
}
