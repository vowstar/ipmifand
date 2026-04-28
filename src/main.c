/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../third_party/argparse/argparse.h"

#include "config.h"
#include "cpu_temp.h"
#include "curve.h"
#include "disk_temp.h"
#include "fan.h"
#include "log.h"

#ifndef IPMIFAND_VERSION
#define IPMIFAND_VERSION "0.2.0"
#endif

#ifndef IPMIFAND_DEFAULT_CONF
#define IPMIFAND_DEFAULT_CONF "/etc/ipmifand/ipmifand.conf"
#endif

static volatile sig_atomic_t g_should_exit = 0;

static void on_signal(int signo)
{
    (void)signo;
    g_should_exit = 1;
}

static int read_temp(const zone_config_t *z)
{
    if (z->source == SOURCE_DISK) {
        return disk_temp_max();
    }
    return cpu_temp_max(z->sensor_cmd);
}

static void update_zone(const char *label, const zone_config_t *z, int dry_run)
{
    int t = read_temp(z);
    if (t < 0) {
        log_warn("%s: failed to read temperature", label);
        return;
    }
    int pwm = curve_eval(&z->curve, t, z->pwm_min, z->pwm_max);
    log_info("%s: temp=%dC pwm=%d", label, t, pwm);
    fan_set_pwm(z->fan_cmd, pwm, dry_run);
}

int main(int argc, const char **argv)
{
    const char *conf_path = IPMIFAND_DEFAULT_CONF;
    int dry_run = 0;
    int show_version = 0;

    static const char *const usages[] = {
        "ipmifand [options]",
        NULL,
    };

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('c', "config", &conf_path,
                   "configuration file (default: " IPMIFAND_DEFAULT_CONF ")",
                   NULL, 0, 0),
        OPT_BOOLEAN('n', "dry-run", &dry_run,
                    "log commands without executing them",
                    NULL, 0, 0),
        OPT_BOOLEAN('v', "verbose", &log_verbose, "verbose logging",
                    NULL, 0, 0),
        OPT_BOOLEAN('V', "version", &show_version, "print version and exit",
                    NULL, 0, 0),
        OPT_END(),
    };

    struct argparse ap;
    argparse_init(&ap, options, usages, 0);
    argparse_describe(&ap,
                      "\nIPMI fan daemon: drive Supermicro fan zones from CPU"
                      " and disk temperatures.",
                      NULL);
    argc = argparse_parse(&ap, argc, argv);
    (void)argc;

    if (show_version) {
        printf("ipmifand %s\n", IPMIFAND_VERSION);
        return 0;
    }

    config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    if (config_load(&cfg, conf_path) != 0) {
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    log_info("ipmifand %s starting (config=%s, dry_run=%d)",
             IPMIFAND_VERSION, conf_path, dry_run);

    long now = 0;
    long next_cpu = 0;
    long next_peri = 0;

    while (!g_should_exit) {
        if (now >= next_cpu) {
            update_zone("cpu", &cfg.cpu, dry_run);
            next_cpu = now + cfg.cpu.interval;
        }
        if (now >= next_peri) {
            update_zone("peri", &cfg.peri, dry_run);
            next_peri = now + cfg.peri.interval;
        }

        for (int i = 0; i < cfg.tick && !g_should_exit; i++) {
            sleep(1);
        }
        now += cfg.tick;
    }

    log_info("shutting down at t=%lds", now);

    if (cfg.restore_on_exit && cfg.restore_cmd) {
        log_info("restoring BIOS automatic fan control");
        fan_run(cfg.restore_cmd, dry_run);
    }

    config_free(&cfg);
    return 0;
}
