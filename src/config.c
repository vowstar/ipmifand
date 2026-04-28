/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../third_party/inih/ini.h"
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

static void replace_str(char **slot, const char *s)
{
    free(*slot);
    *slot = dup_str(s);
}

static int parse_bool(const char *s)
{
    if (!s) {
        return 0;
    }
    if (!strcasecmp(s, "1") || !strcasecmp(s, "true") ||
        !strcasecmp(s, "yes") || !strcasecmp(s, "on")) {
        return 1;
    }
    return 0;
}

static int handler(void *user, const char *section, const char *name,
                   const char *value)
{
    config_t *cfg = (config_t *)user;
    zone_config_t *zone = NULL;

    if (!strcasecmp(section, "global")) {
        if (!strcasecmp(name, "tick")) {
            cfg->tick = atoi(value);
        } else if (!strcasecmp(name, "restore_cmd")) {
            replace_str(&cfg->restore_cmd, value);
        } else if (!strcasecmp(name, "restore_on_exit")) {
            cfg->restore_on_exit = parse_bool(value);
        } else {
            log_warn("unknown key in [global]: %s", name);
        }
        return 1;
    }

    if (!strcasecmp(section, "cpu")) {
        zone = &cfg->cpu;
    } else if (!strcasecmp(section, "peri")) {
        zone = &cfg->peri;
    } else {
        log_warn("unknown section: %s", section);
        return 1;
    }

    if (!strcasecmp(name, "interval")) {
        zone->interval = atoi(value);
    } else if (!strcasecmp(name, "pwm_min")) {
        zone->pwm_min = atoi(value);
    } else if (!strcasecmp(name, "pwm_max")) {
        zone->pwm_max = atoi(value);
    } else if (!strcasecmp(name, "source")) {
        if (!strcasecmp(value, "cmd")) {
            zone->source = SOURCE_CMD;
        } else if (!strcasecmp(value, "disk")) {
            zone->source = SOURCE_DISK;
        } else {
            log_warn("[%s] unknown source: %s", section, value);
            return 0;
        }
    } else if (!strcasecmp(name, "sensor_cmd")) {
        replace_str(&zone->sensor_cmd, value);
    } else if (!strcasecmp(name, "fan_cmd")) {
        replace_str(&zone->fan_cmd, value);
    } else if (!strcasecmp(name, "curve")) {
        curve_free(&zone->curve);
        if (curve_parse(&zone->curve, value) != 0) {
            log_err("[%s] invalid curve: %s", section, value);
            return 0;
        }
    } else {
        log_warn("[%s] unknown key: %s", section, name);
    }

    return 1;
}

static void zone_defaults(zone_config_t *z, sensor_source_t src,
                          int interval)
{
    z->interval = interval;
    z->pwm_min = 8;
    z->pwm_max = 255;
    z->source = src;
    z->sensor_cmd = NULL;
    z->fan_cmd = NULL;
    z->curve.points = NULL;
    z->curve.n = 0;
}

int config_load(config_t *cfg, const char *path)
{
    cfg->tick = 1;
    cfg->restore_cmd = NULL;
    cfg->restore_on_exit = 1;
    zone_defaults(&cfg->cpu, SOURCE_CMD, 3);
    zone_defaults(&cfg->peri, SOURCE_DISK, 10);

    int rc = ini_parse(path, handler, cfg);
    if (rc < 0) {
        log_err("cannot read config: %s", path);
        return -1;
    }
    if (rc > 0) {
        log_err("config parse error at line %d in %s", rc, path);
        return -1;
    }

    if (cfg->cpu.curve.n == 0 || !cfg->cpu.fan_cmd) {
        log_err("[cpu] section missing curve or fan_cmd");
        return -1;
    }
    if (cfg->peri.curve.n == 0 || !cfg->peri.fan_cmd) {
        log_err("[peri] section missing curve or fan_cmd");
        return -1;
    }
    if (cfg->cpu.source == SOURCE_CMD && !cfg->cpu.sensor_cmd) {
        log_err("[cpu] source=cmd but sensor_cmd unset");
        return -1;
    }
    if (cfg->peri.source == SOURCE_CMD && !cfg->peri.sensor_cmd) {
        log_err("[peri] source=cmd but sensor_cmd unset");
        return -1;
    }

    return 0;
}

void config_free(config_t *cfg)
{
    free(cfg->restore_cmd);
    free(cfg->cpu.sensor_cmd);
    free(cfg->cpu.fan_cmd);
    curve_free(&cfg->cpu.curve);
    free(cfg->peri.sensor_cmd);
    free(cfg->peri.fan_cmd);
    curve_free(&cfg->peri.curve);
    memset(cfg, 0, sizeof(*cfg));
}
