/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "config.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../third_party/inih/ini.h"
#include "ipmi.h"
#include "log.h"

static char *dup_str(const char *s)
{
    if (!s) {
        return NULL;
    }
    size_t len = strlen(s);
    char *out = malloc(len + 1);
    if (!out) {
        return NULL;
    }
    memcpy(out, s, len + 1);
    return out;
}

static int replace_str(char **slot, const char *s)
{
    char *replacement = dup_str(s);
    if (!replacement) {
        return -1;
    }
    free(*slot);
    *slot = replacement;
    return 0;
}

static int uses_local_ipmi_backend(const config_t *cfg)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    return profile && profile->backend != PROFILE_BACKEND_COMMAND_TEMPLATE;
}

static int uses_template_backend(const config_t *cfg)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    return profile && profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE;
}

static int parse_int(const char *s, int *out)
{
    if (!s || !*s || !out) {
        return -1;
    }
    errno = 0;
    char *end = NULL;
    long value = strtol(s, &end, 10);
    while (end && (*end == ' ' || *end == '\t')) {
        end++;
    }
    if (errno != 0 || end == s || !end || *end != '\0' ||
        value < INT_MIN || value > INT_MAX) {
        return -1;
    }
    *out = (int)value;
    return 0;
}

static int parse_bool(const char *s, int *out)
{
    if (!s || !out) {
        return -1;
    }
    if (!strcasecmp(s, "1") || !strcasecmp(s, "true") ||
        !strcasecmp(s, "yes") || !strcasecmp(s, "on")) {
        *out = 1;
        return 0;
    }
    if (!strcasecmp(s, "0") || !strcasecmp(s, "false") ||
        !strcasecmp(s, "no") || !strcasecmp(s, "off")) {
        *out = 0;
        return 0;
    }
    return -1;
}

static int assign_int(const char *section, const char *name,
                      const char *value, int *slot)
{
    if (parse_int(value, slot) != 0) {
        log_err("[%s] %s is not an integer: %s", section, name, value);
        return 0;
    }
    return 1;
}

static int global_key(config_t *cfg, const char *name, const char *value)
{
    if (!strcasecmp(name, "tick")) {
        return assign_int("global", name, value, &cfg->tick);
    }
    if (!strcasecmp(name, "profile")) {
        if (profile_parse_config(value, &cfg->profile) == 0) {
            return 1;
        }
        log_err("[global] unknown profile: %s", value);
        return 0;
    }
    if (!strcasecmp(name, "restore_cmd")) {
        return replace_str(&cfg->restore_cmd, value) == 0;
    }
    if (!strcasecmp(name, "command_timeout")) {
        return assign_int("global", name, value, &cfg->command_timeout);
    }
    if (!strcasecmp(name, "startup_timeout")) {
        return assign_int("global", name, value, &cfg->startup_timeout);
    }
    if (!strcasecmp(name, "startup_poll")) {
        return assign_int("global", name, value, &cfg->startup_poll);
    }
    if (!strcasecmp(name, "startup_valid_samples")) {
        return assign_int("global", name, value,
                          &cfg->startup_valid_samples);
    }
    if (!strcasecmp(name, "pwm_floor")) {
        return assign_int("global", name, value, &cfg->pwm_floor);
    }
    if (!strcasecmp(name, "down_hysteresis")) {
        return assign_int("global", name, value, &cfg->down_hysteresis);
    }
    if (!strcasecmp(name, "down_delay")) {
        return assign_int("global", name, value, &cfg->down_delay);
    }
    if (!strcasecmp(name, "expected_fans")) {
        return assign_int("global", name, value, &cfg->expected_fans);
    }
    if (!strcasecmp(name, "fan_min_rpm")) {
        return assign_int("global", name, value, &cfg->fan_min_rpm);
    }
    if (!strcasecmp(name, "rpm_interval")) {
        return assign_int("global", name, value, &cfg->rpm_interval);
    }
    if (!strcasecmp(name, "ipmi_device")) {
        return replace_str(&cfg->ipmi_device, value) == 0;
    }
    if (!strcasecmp(name, "restore_on_exit")) {
        if (parse_bool(value, &cfg->restore_on_exit) != 0) {
            log_err("[global] invalid boolean for %s: %s", name, value);
            return 0;
        }
        cfg->restore_on_exit_configured = 1;
        return 1;
    }
    log_err("unknown key in [global]: %s", name);
    return 0;
}

static int sensor_key(sensor_config_t *sensor, const char *section,
                      const char *name, const char *value)
{
    if (!strcasecmp(name, "interval")) {
        return assign_int(section, name, value, &sensor->interval);
    }
    if (!strcasecmp(name, "pwm_min")) {
        return assign_int(section, name, value, &sensor->pwm_min);
    }
    if (!strcasecmp(name, "pwm_max")) {
        return assign_int(section, name, value, &sensor->pwm_max);
    }
    if (!strcasecmp(name, "source")) {
        if (!strcasecmp(value, "cmd")) {
            sensor->source = SOURCE_CMD;
            sensor->source_configured = 1;
            return 1;
        }
        if (!strcasecmp(value, "disk")) {
            sensor->source = SOURCE_DISK;
            sensor->source_configured = 1;
            return 1;
        }
        log_err("[%s] unknown source: %s", section, value);
        return 0;
    }
    if (!strcasecmp(name, "sensor_cmd")) {
        return replace_str(&sensor->sensor_cmd, value) == 0;
    }
    if (!strcasecmp(name, "fan_cmd")) {
        return replace_str(&sensor->fan_cmd, value) == 0;
    }
    if (!strcasecmp(name, "devices")) {
        return replace_str(&sensor->devices, value) == 0;
    }
    if (!strcasecmp(name, "expected_disks")) {
        return assign_int(section, name, value, &sensor->expected_disks);
    }
    if (!strcasecmp(name, "expected_readings")) {
        return assign_int(section, name, value, &sensor->expected_readings);
    }
    if (!strcasecmp(name, "curve")) {
        curve_free(&sensor->curve);
        if (curve_parse(&sensor->curve, value) != 0) {
            log_err("[%s] invalid curve: %s", section, value);
            return 0;
        }
        return 1;
    }
    log_err("unknown key in [%s]: %s", section, name);
    return 0;
}

static int handler(void *user, const char *section, const char *name,
                   const char *value)
{
    config_t *cfg = (config_t *)user;
    if (!strcasecmp(section, "global")) {
        return global_key(cfg, name, value);
    }
    if (!strcasecmp(section, "cpu")) {
        return sensor_key(&cfg->cpu, section, name, value);
    }
    if (!strcasecmp(section, "peri") || !strcasecmp(section, "disk")) {
        return sensor_key(&cfg->disk, section, name, value);
    }
    log_err("unknown section: %s", section);
    return 0;
}

static void sensor_defaults(sensor_config_t *sensor, sensor_source_t source,
                            int interval)
{
    memset(sensor, 0, sizeof(*sensor));
    sensor->interval = interval;
    sensor->pwm_min = 8;
    sensor->pwm_max = 255;
    sensor->source = source;
}

static int in_range(const char *name, int value, int minimum, int maximum)
{
    if (value < minimum || value > maximum) {
        log_err("%s=%d outside supported range %d..%d",
                name, value, minimum, maximum);
        return 0;
    }
    return 1;
}

static int count_device_tokens(const char *devices)
{
    if (!devices) {
        return 0;
    }
    char *copy = dup_str(devices);
    if (!copy) {
        return -1;
    }
    int count = 0;
    char *seen[128] = {0};
    char *saveptr = NULL;
    for (char *token = strtok_r(copy, " ,\t", &saveptr); token;
         token = strtok_r(NULL, " ,\t", &saveptr)) {
        if (strncmp(token, "/dev/", 5) != 0 || token[5] == '\0') {
            log_err("[disk] invalid device path: %s", token);
            free(copy);
            return -1;
        }
        for (int i = 0; i < count; i++) {
            if (!strcmp(seen[i], token)) {
                log_err("[disk] duplicate device path: %s", token);
                free(copy);
                return -1;
            }
        }
        if (count >= (int)(sizeof(seen) / sizeof(seen[0]))) {
            free(copy);
            return -1;
        }
        seen[count] = token;
        count++;
    }
    free(copy);
    return count;
}

static int valid_fan_template(const char *value)
{
    int conversions = 0;
    for (const char *p = value; p && *p; p++) {
        if (*p != '%') {
            continue;
        }
        if (p[1] == '%') {
            p++;
            continue;
        }
        if (!strncmp(p, "%02x", 4)) {
            p += 3;
        } else if (!strncmp(p, "%x", 2) || !strncmp(p, "%d", 2)) {
            p++;
        } else {
            return 0;
        }
        conversions++;
    }
    return conversions == 1;
}

static int validate_sensor(const config_t *cfg, const char *section,
                           const sensor_config_t *sensor)
{
    int ok = 1;
    ok &= in_range("sensor interval", sensor->interval, 1, 3600);
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    if (!profile) {
        log_err("[%s] invalid internal profile", section);
        return -1;
    }
    int duty_max = profile->duty_max;
    int temperature_min = uses_local_ipmi_backend(cfg) ? 0 : -50;
    int temperature_max = uses_local_ipmi_backend(cfg)
                              ? (!strcmp(section, "cpu") ? 125 : 100)
                              : 150;
    ok &= in_range("pwm_min", sensor->pwm_min, 0, duty_max);
    ok &= in_range("pwm_max", sensor->pwm_max, 0, duty_max);
    if (sensor->pwm_min > sensor->pwm_max) {
        log_err("[%s] pwm_min must not exceed pwm_max", section);
        ok = 0;
    }
    if (sensor->curve.n < 2) {
        log_err("[%s] curve requires at least two points", section);
        ok = 0;
    } else {
        for (int i = 0; i < sensor->curve.n; i++) {
            const curve_point_t *point = &sensor->curve.points[i];
            if (point->temp < temperature_min ||
                point->temp > temperature_max || point->pwm < 0 ||
                point->pwm > duty_max) {
                log_err("[%s] curve point %d:%d outside profile range",
                        section, point->temp, point->pwm);
                ok = 0;
            }
            if (uses_local_ipmi_backend(cfg) && i > 0 &&
                point->temp == sensor->curve.points[i - 1].temp) {
                log_err("[%s] %s curve temperatures must increase", section,
                        profile->name);
                ok = 0;
            }
            if (uses_local_ipmi_backend(cfg) && i > 0 &&
                point->pwm < sensor->curve.points[i - 1].pwm) {
                log_err("[%s] %s fan duty must not fall as temperature rises",
                        section, profile->name);
                ok = 0;
            }
        }
    }
    if (uses_local_ipmi_backend(cfg) && sensor->pwm_max != 100) {
        log_err("[%s] %s requires pwm_max=100", section, profile->name);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) && sensor->curve.n > 0 &&
        sensor->curve.points[sensor->curve.n - 1].pwm != 100) {
        log_err("[%s] %s curve must end at 100%% duty", section,
                profile->name);
        ok = 0;
    }
    if (!strcmp(section, "cpu")) {
        if (uses_local_ipmi_backend(cfg) &&
            sensor->source != SOURCE_IPMI) {
            log_err("[cpu] internal %s sensor-source invariant failed",
                    profile->name);
            ok = 0;
        }
        if (uses_template_backend(cfg) && sensor->source == SOURCE_CMD &&
            (!sensor->sensor_cmd || !*sensor->sensor_cmd)) {
            log_err("[cpu] source=cmd and a non-empty sensor_cmd are required");
            ok = 0;
        }
        if (uses_local_ipmi_backend(cfg) &&
            sensor->expected_readings != (int)profile->cpu_sensor_count) {
            log_err("[cpu] %s requires exactly %zu CPU readings",
                    profile->name, profile->cpu_sensor_count);
            ok = 0;
        }
        if (uses_local_ipmi_backend(cfg) && sensor->sensor_cmd) {
            log_err("[cpu] %s forbids sensor_cmd; CPU sensor reads are fixed "
                    "to local IPMI", profile->name);
            ok = 0;
        }
        if (uses_template_backend(cfg) && sensor->source == SOURCE_IPMI) {
            log_err("[cpu] command-template profile has an invalid source");
            ok = 0;
        }
    } else {
        if (uses_local_ipmi_backend(cfg) &&
            sensor->source != SOURCE_DISK) {
            log_err("[peri] %s requires source=disk", profile->name);
            ok = 0;
        }
        if (sensor->source == SOURCE_CMD &&
            (!sensor->sensor_cmd || !*sensor->sensor_cmd)) {
            log_err("[peri] source=cmd requires a non-empty sensor_cmd");
            ok = 0;
        }
        if (uses_local_ipmi_backend(cfg)) {
            if (sensor->sensor_cmd) {
                log_err("[peri] %s forbids sensor_cmd", profile->name);
                ok = 0;
            }
            if (sensor->expected_disks <= 0) {
                log_err("[peri] expected_disks > 0 is required");
                ok = 0;
            }
            int count = count_device_tokens(sensor->devices);
            if (count < 0 || count != sensor->expected_disks) {
                log_err("[peri] devices contains %d entries, expected_disks=%d",
                        count, sensor->expected_disks);
                ok = 0;
            }
        }
    }
    if (uses_template_backend(cfg) &&
        (!sensor->fan_cmd || !*sensor->fan_cmd)) {
        log_err("[%s] command-template profile requires fan_cmd", section);
        ok = 0;
    } else if (uses_template_backend(cfg) &&
               !valid_fan_template(sensor->fan_cmd)) {
        log_err("[%s] fan_cmd needs exactly one safe %%02x, %%x, or %%d",
                section);
        ok = 0;
    } else if (uses_local_ipmi_backend(cfg) && sensor->fan_cmd) {
        log_err("[%s] %s forbids fan_cmd", section, profile->name);
        ok = 0;
    }
    return ok ? 0 : -1;
}

int config_load(config_t *cfg, const char *path)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->tick = 1;
    cfg->command_timeout = 30;
    cfg->startup_timeout = 120;
    cfg->startup_poll = 5;
    cfg->startup_valid_samples = 3;
    cfg->pwm_floor = 34;
    cfg->down_hysteresis = 2;
    cfg->down_delay = 60;
    cfg->expected_fans = 8;
    cfg->fan_min_rpm = 500;
    cfg->rpm_interval = 10;
    cfg->ipmi_device = dup_str(IPMIFAND_LOCAL_IPMI_DEVICE);
    cfg->restore_on_exit = 1;
    cfg->profile = PROFILE_V0_2_COMPAT;
    sensor_defaults(&cfg->cpu, SOURCE_CMD, 3);
    sensor_defaults(&cfg->disk, SOURCE_DISK, 10);
    if (!cfg->ipmi_device) {
        return -1;
    }

    int rc = ini_parse(path, handler, cfg);
    if (rc < 0) {
        log_err("cannot read config: %s", path);
        return -1;
    }
    if (rc > 0) {
        log_err("config parse error at line %d in %s", rc, path);
        return -1;
    }

    int ok = 1;
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    if (uses_local_ipmi_backend(cfg)) {
        if (cfg->cpu.source_configured || cfg->disk.source_configured) {
            log_err("%s fixes CPU to local IPMI and disks to SMART; remove "
                    "source from [cpu] and [peri]", profile->name);
            ok = 0;
        }
        cfg->cpu.source = SOURCE_IPMI;
        cfg->disk.source = SOURCE_DISK;
    }
    ok &= in_range("tick", cfg->tick, 1, 60);
    ok &= in_range("command_timeout", cfg->command_timeout, 1, 30);
    ok &= in_range("startup_timeout", cfg->startup_timeout, 1, 600);
    ok &= in_range("startup_poll", cfg->startup_poll, 1, 60);
    ok &= in_range("startup_valid_samples", cfg->startup_valid_samples, 1, 20);
    ok &= in_range("pwm_floor", cfg->pwm_floor, 0, 100);
    ok &= in_range("down_hysteresis", cfg->down_hysteresis, 0, 20);
    ok &= in_range("down_delay", cfg->down_delay, 0, 3600);
    ok &= in_range("expected_fans", cfg->expected_fans, 1, 64);
    ok &= in_range("fan_min_rpm", cfg->fan_min_rpm, 1, 100000);
    ok &= in_range("rpm_interval", cfg->rpm_interval, 1, 3600);
    if (!cfg->ipmi_device || strncmp(cfg->ipmi_device, "/dev/ipmi", 9) != 0) {
        log_err("ipmi_device must be a /dev/ipmi* path");
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        strcmp(cfg->ipmi_device, IPMIFAND_LOCAL_IPMI_DEVICE) != 0) {
        log_err("%s requires ipmi_device=%s", profile->name,
                IPMIFAND_LOCAL_IPMI_DEVICE);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        cfg->command_timeout < profile->minimum_command_timeout) {
        log_err("%s requires command_timeout >= %d", profile->name,
                profile->minimum_command_timeout);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        profile->maximum_command_timeout > 0 &&
        cfg->command_timeout > profile->maximum_command_timeout) {
        log_err("%s requires command_timeout <= %d", profile->name,
                profile->maximum_command_timeout);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        cfg->pwm_floor < profile->minimum_safe_duty) {
        log_err("%s requires pwm_floor >= %d", profile->name,
                profile->minimum_safe_duty);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        profile->required_fan_readings > 0 &&
        cfg->expected_fans != profile->required_fan_readings) {
        log_err("%s requires expected_fans=%d", profile->name,
                profile->required_fan_readings);
        ok = 0;
    }
    if (validate_sensor(cfg, "cpu", &cfg->cpu) != 0 ||
        validate_sensor(cfg, "peri", &cfg->disk) != 0) {
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        (cfg->cpu.pwm_min < cfg->pwm_floor ||
         cfg->disk.pwm_min < cfg->pwm_floor)) {
        log_err("both source pwm_min values must be >= pwm_floor=%d",
                cfg->pwm_floor);
        ok = 0;
    }
    if (uses_local_ipmi_backend(cfg) &&
        (cfg->restore_cmd || cfg->restore_on_exit_configured)) {
        log_err("%s forbids restore_cmd and restore_on_exit; inactive state "
                "is always the profile's 100%% fail-safe", profile->name);
        ok = 0;
    }
    return ok ? 0 : -1;
}

void config_free(config_t *cfg)
{
    free(cfg->ipmi_device);
    free(cfg->restore_cmd);
    free(cfg->cpu.sensor_cmd);
    free(cfg->cpu.fan_cmd);
    free(cfg->cpu.devices);
    curve_free(&cfg->cpu.curve);
    free(cfg->disk.sensor_cmd);
    free(cfg->disk.fan_cmd);
    free(cfg->disk.devices);
    curve_free(&cfg->disk.curve);
    memset(cfg, 0, sizeof(*cfg));
}
