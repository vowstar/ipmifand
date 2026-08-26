/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../third_party/argparse/argparse.h"

#include "config.h"
#include "cpu_temp.h"
#include "curve.h"
#include "disk_temp.h"
#include "fan.h"
#include "hardware.h"
#include "log.h"
#include "runtime_profile.h"

#ifndef IPMIFAND_VERSION
#define IPMIFAND_VERSION "0.4.1"
#endif

#ifndef IPMIFAND_DEFAULT_CONF
#define IPMIFAND_DEFAULT_CONF "/etc/ipmifand/ipmifand.conf"
#endif

#ifndef IPMIFAND_RUNTIME_DIR
#define IPMIFAND_RUNTIME_DIR "/run/ipmifand"
#endif

#ifndef IPMIFAND_DMI_BOARD_VENDOR
#define IPMIFAND_DMI_BOARD_VENDOR "/sys/class/dmi/id/board_vendor"
#endif

#ifndef IPMIFAND_DMI_BOARD_NAME
#define IPMIFAND_DMI_BOARD_NAME "/sys/class/dmi/id/board_name"
#endif

typedef struct {
    int cpu_temp;
    int disk_temp;
    int applied_pwm;
    int down_candidate;
    int64_t down_since;
} runtime_state_t;

static volatile sig_atomic_t g_should_exit = 0;

static void on_signal(int signo)
{
    (void)signo;
    g_should_exit = 1;
}

static int64_t monotonic_sec(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return -1;
    }
    return ts.tv_sec;
}

static void sleep_interruptible(int seconds)
{
    for (int i = 0; i < seconds && !g_should_exit; i++) {
        sleep(1);
    }
}

static int maximum(int a, int b)
{
    return a > b ? a : b;
}

static profile_backend_t config_backend(const config_t *cfg)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    return profile ? profile->backend : PROFILE_BACKEND_COMMAND_TEMPLATE;
}

static int verify_hardware_profile(control_profile_t profile,
                                   int require_explicit)
{
    const profile_descriptor_t *descriptor = profile_descriptor(profile);
    if (!descriptor) {
        log_err("invalid internal control profile");
        return -1;
    }
    if (!descriptor->expected_board_vendor ||
        !descriptor->expected_board_name) {
        if (require_explicit) {
            log_err("v0.2 configuration has no explicit model profile; "
                    "platform cannot be verified");
            return -1;
        }
        log_warn("v0.2 configuration without profile: preserving command-"
                 "template behavior without a DMI model gate");
        return 0;
    }
    char vendor[128];
    char board_name[128];
    if (hardware_read_dmi_value(IPMIFAND_DMI_BOARD_VENDOR, vendor,
                                sizeof(vendor)) != 0 ||
        hardware_read_dmi_value(IPMIFAND_DMI_BOARD_NAME, board_name,
                                sizeof(board_name)) != 0) {
        log_err("cannot read DMI baseboard identity: %s", strerror(errno));
        return -1;
    }
    if (!hardware_identity_matches(profile, vendor, board_name)) {
        log_err("profile %s requires %s %s; detected %s %s; refusing "
                "hardware access", descriptor->name,
                descriptor->expected_board_vendor,
                descriptor->expected_board_name, vendor, board_name);
        return -1;
    }
    log_info("platform verified for %s: %s %s", descriptor->name, vendor,
             board_name);
    return 0;
}

static int requested_pwm(const config_t *cfg, int cpu_temp, int disk_temp,
                         int hysteresis)
{
    int cpu = curve_eval(&cfg->cpu.curve, cpu_temp + hysteresis,
                         cfg->cpu.pwm_min, cfg->cpu.pwm_max);
    int disk = curve_eval(&cfg->disk.curve, disk_temp + hysteresis,
                          cfg->disk.pwm_min, cfg->disk.pwm_max);
    int target = maximum(cpu, disk);
    if (target < cfg->pwm_floor) {
        target = cfg->pwm_floor;
    }
    if (target > 100) {
        target = 100;
    }
    return target;
}

static int cpu_requested_pwm(const config_t *cfg, int cpu_temp)
{
    int target = curve_eval(&cfg->cpu.curve, cpu_temp, cfg->cpu.pwm_min,
                            cfg->cpu.pwm_max);
    return target < cfg->pwm_floor ? cfg->pwm_floor : target;
}

static int disk_requested_pwm(const config_t *cfg, int disk_temp)
{
    int target = curve_eval(&cfg->disk.curve, disk_temp, cfg->disk.pwm_min,
                            cfg->disk.pwm_max);
    return target < cfg->pwm_floor ? cfg->pwm_floor : target;
}

static int read_cpu(const config_t *cfg, int *temperature)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    if (!profile || profile->cpu_sensor_count == 0) {
        return -1;
    }
    int found = 0;
    int value = cpu_temp_local_ipmi(profile->cpu_sensors,
                                    profile->cpu_sensor_count,
                                    cfg->command_timeout, &found);
    if (value < 0) {
        return -1;
    }
    *temperature = value;
    log_info("CPU sample: max=%dC readings=%d/%d", value, found,
             cfg->cpu.expected_readings);
    return 0;
}

static int read_disks(const config_t *cfg, int *temperature)
{
    int found = 0;
    int value = disk_temp_max(cfg->disk.devices, cfg->disk.expected_disks,
                              cfg->command_timeout, &found);
    if (value < 0) {
        return -1;
    }
    *temperature = value;
    log_info("disk sample: max=%dC readings=%d/%d", value, found,
             cfg->disk.expected_disks);
    return 0;
}

/*
 * A lowering-authority sample: every profile CPU sensor, configured disk,
 * fan RPM reading, and backend duty readback must succeed in this round.
 */
static int full_health_sample(const config_t *cfg, int current_pwm,
                              runtime_state_t *state, int dry_run)
{
    int cpu = -1;
    int disk = -1;
    if (read_cpu(cfg, &cpu) != 0) {
        return -1;
    }
    int urgent = cpu_requested_pwm(cfg, cpu);
    if (urgent > current_pwm) {
        log_info("CPU rise during health sample: immediate %d%% -> %d%%",
                 current_pwm, urgent);
        if (fan_apply_pwm(config_backend(cfg), urgent,
                          cfg->command_timeout, dry_run) != 0) {
            return -1;
        }
        state->cpu_temp = cpu;
        state->applied_pwm = urgent;
        state->down_candidate = -1;
        state->down_since = 0;
        return 1;
    }
    if (read_disks(cfg, &disk) != 0) {
        return -1;
    }
    urgent = disk_requested_pwm(cfg, disk);
    if (urgent > current_pwm) {
        log_info("disk rise during health sample: immediate %d%% -> %d%%",
                 current_pwm, urgent);
        if (fan_apply_pwm(config_backend(cfg), urgent,
                          cfg->command_timeout, dry_run) != 0) {
            return -1;
        }
        state->disk_temp = disk;
        state->applied_pwm = urgent;
        state->down_candidate = -1;
        state->down_since = 0;
        return 1;
    }
    if (fan_check_rpm(cfg->expected_fans, cfg->fan_min_rpm,
                      cfg->command_timeout, dry_run) != 0) {
        return -1;
    }
    if (fan_verify_state(config_backend(cfg), current_pwm,
                         cfg->command_timeout, dry_run) != 0) {
        return -1;
    }
    state->cpu_temp = cpu;
    state->disk_temp = disk;
    return 0;
}

static int establish_failsafe(const config_t *cfg, runtime_state_t *state,
                              int dry_run)
{
    if (fan_force_full(config_backend(cfg), cfg->command_timeout,
                       dry_run) != 0) {
        return -1;
    }
    state->applied_pwm = 100;
    state->down_candidate = -1;
    state->down_since = 0;
    return 0;
}

/*
 * Return 0 only after a decrease has settled with healthy RPM and readback,
 * 1 after recovering to the profile fail-safe, or -1 on fatal failure.
 */
static int apply_target(const config_t *cfg, runtime_state_t *state,
                        int target, int dry_run)
{
    if (target < cfg->pwm_floor || target > 100) {
        log_err("internal target %d outside configured safe range %d..100",
                target, cfg->pwm_floor);
        return -1;
    }
    int previous = state->applied_pwm;
    if (previous >= 0 && target < previous && g_should_exit) {
        goto decrease_rejected;
    }
    if (fan_apply_pwm(config_backend(cfg), target, cfg->command_timeout,
                      dry_run) == 0) {
        if (previous >= 0 && target < previous) {
            const profile_descriptor_t *profile =
                profile_descriptor(cfg->profile);
            if (!profile || profile->decrease_settle_seconds <= 0) {
                log_err("profile has no safe post-decrease settle contract");
                if (establish_failsafe(cfg, state, dry_run) != 0) {
                    return -1;
                }
                return 1;
            }
            log_info("decrease written; waiting %ds before RPM and state "
                     "authorization", profile->decrease_settle_seconds);
            sleep_interruptible(profile->decrease_settle_seconds);
            if (g_should_exit) {
                goto decrease_rejected;
            }
            if (fan_check_rpm(cfg->expected_fans, cfg->fan_min_rpm,
                              cfg->command_timeout, dry_run) != 0) {
                goto decrease_rejected;
            }
            if (g_should_exit) {
                goto decrease_rejected;
            }
            if (fan_verify_state(profile->backend, target,
                                 cfg->command_timeout, dry_run) != 0) {
                goto decrease_rejected;
            }
            if (g_should_exit) {
                goto decrease_rejected;
            }
            log_info("decrease authorized: RPM and backend state healthy at "
                     "%d%%", target);
        }
        state->applied_pwm = target;
        state->down_candidate = -1;
        state->down_since = 0;
        return 0;
    }
    log_err("fan write/readback failed; forcing the profile fail-safe to "
            "100%% duty");
    if (establish_failsafe(cfg, state, dry_run) != 0) {
        return -1;
    }
    return 1;

decrease_rejected:
    log_warn("decrease was not authorized after settling; re-establishing "
             "the profile fail-safe");
    if (establish_failsafe(cfg, state, dry_run) != 0) {
        return -1;
    }
    return 1;
}

/*
 * Keep 100% until N consecutive complete samples, then authorize any decrease
 * only after its model-specific settle time and a fresh RPM/readback check.
 * This is used both at boot and after any sensor/RPM/readback fault. A timeout
 * leaves the profile's fail-safe active and returns failure so systemd can
 * restart the daemon.
 */
static int qualify_and_leave_failsafe(const config_t *cfg,
                                      runtime_state_t *state, int dry_run)
{
    int64_t start = monotonic_sec();
    int valid = 0;
    if (start < 0) {
        return -1;
    }
    while (!g_should_exit) {
        if (full_health_sample(cfg, 100, state, dry_run) == 0) {
            valid++;
            log_info("protected startup/recovery sample %d/%d valid",
                     valid, cfg->startup_valid_samples);
            if (valid >= cfg->startup_valid_samples) {
                if (g_should_exit) {
                    return 1;
                }
                int target = requested_pwm(cfg, state->cpu_temp,
                                           state->disk_temp, 0);
                log_info("leaving fail-safe: cpu=%dC disk=%dC target=%d%%",
                         state->cpu_temp, state->disk_temp, target);
                int rc = apply_target(cfg, state, target, dry_run);
                if (rc == 0) {
                    return 0;
                }
                if (rc < 0) {
                    return -1;
                }
                valid = 0;
            }
        } else {
            log_warn("protected sample failed; remain at 100%% and reset count");
            valid = 0;
            if (establish_failsafe(cfg, state, dry_run) != 0) {
                return -1;
            }
        }

        int64_t now = monotonic_sec();
        if (now < 0 || now - start >= cfg->startup_timeout) {
            log_err("could not collect %d consecutive complete samples in %ds",
                    cfg->startup_valid_samples, cfg->startup_timeout);
            return -1;
        }
        sleep_interruptible(cfg->startup_poll);
    }
    return 1;
}

static int enter_fault_recovery(const config_t *cfg, runtime_state_t *state,
                                const char *reason, int dry_run)
{
    log_err("%s, entering the profile 100%% fail-safe", reason);
    if (establish_failsafe(cfg, state, dry_run) != 0) {
        return -1;
    }
    return qualify_and_leave_failsafe(cfg, state, dry_run);
}

static int template_temperature(const config_t *cfg,
                                const sensor_config_t *sensor)
{
    if (sensor->source == SOURCE_DISK) {
        int found = 0;
        return disk_temp_max(sensor->devices, sensor->expected_disks,
                             cfg->command_timeout, &found);
    }
    int found = 0;
    return cpu_temp_max(sensor->sensor_cmd, sensor->expected_readings,
                        cfg->command_timeout, &found);
}

static void template_update(const config_t *cfg, const char *label,
                            const sensor_config_t *sensor)
{
    int temperature = template_temperature(cfg, sensor);
    if (temperature < 0) {
        log_warn("%s: failed to read temperature", label);
        return;
    }
    int pwm = curve_eval(&sensor->curve, temperature, sensor->pwm_min,
                         sensor->pwm_max);
    log_info("%s: temp=%dC pwm=%d", label, temperature, pwm);
    if (fan_template_set(sensor->fan_cmd, pwm, cfg->command_timeout, 0) != 0) {
        log_warn("%s: fan command failed", label);
    }
}

static int template_loop(const config_t *cfg)
{
    long elapsed = 0;
    long next_cpu = 0;
    long next_peri = 0;
    while (!g_should_exit) {
        if (elapsed >= next_cpu) {
            template_update(cfg, "cpu", &cfg->cpu);
            next_cpu = elapsed + cfg->cpu.interval;
        }
        if (elapsed >= next_peri) {
            template_update(cfg, "peri", &cfg->disk);
            next_peri = elapsed + cfg->disk.interval;
        }
        sleep_interruptible(cfg->tick);
        elapsed += cfg->tick;
    }
    if (cfg->restore_on_exit && cfg->restore_cmd) {
        log_info("command-template backend: restoring configured fan control");
        return fan_template_run(cfg->restore_cmd, cfg->command_timeout, 0);
    }
    return 0;
}

static int apply_builtin_failsafe(const profile_descriptor_t *profile,
                                  int dry_run)
{
    if (!profile || profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE ||
        profile->cleanup_command_timeout <= 0) {
        log_err("profile has no valid built-in cleanup contract");
        return -1;
    }
    fan_prepare_local_ipmi(profile->cleanup_command_timeout, dry_run);
    return fan_force_full(profile->backend, profile->cleanup_command_timeout,
                          dry_run);
}

static int apply_profile_failsafe(const config_t *cfg, int dry_run)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    if (!profile || profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE) {
        log_info("command-template backend has no built-in raw-IPMI "
                 "fail-safe action");
        return 0;
    }
    return apply_builtin_failsafe(profile, dry_run);
}

static int service_cleanup(const char *service_result, int dry_run)
{
    if (!service_result || !*service_result) {
        log_err("--service-cleanup requires a non-empty systemd result");
        return -1;
    }
    if (!strcmp(service_result, "success")) {
        log_info("successful service stop requires no fallback cleanup");
        return 0;
    }
    control_profile_t active_profile = PROFILE_SUPERMICRO_X10DRC;
    if (runtime_profile_read(IPMIFAND_RUNTIME_DIR, &active_profile) != 0) {
        log_err("cannot bind failed service cleanup to an active profile: %s",
                strerror(errno));
        return -1;
    }
    int rc = 0;
    const profile_descriptor_t *profile = profile_descriptor(active_profile);
    if (!profile || profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE) {
        log_info("command-template cleanup sends no built-in raw commands");
    } else {
        log_warn("systemd service result is %s; applying %s 100%% fail-safe",
                 service_result, profile->name);
        if (verify_hardware_profile(active_profile, 1) != 0) {
            rc = -1;
        } else {
            rc = apply_builtin_failsafe(profile, dry_run);
        }
    }
    if (!dry_run && rc == 0 &&
        runtime_profile_clear(IPMIFAND_RUNTIME_DIR) != 0) {
        log_warn("could not clear active profile marker: %s", strerror(errno));
    } else if (dry_run) {
        log_info("dry-run: retaining active profile marker");
    } else if (rc != 0) {
        log_warn("cleanup failed; retaining active profile marker");
    }
    return rc;
}

static int dry_run_once(const config_t *cfg)
{
    const profile_descriptor_t *profile = profile_descriptor(cfg->profile);
    if (profile && profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE) {
        int cpu_pwm = curve_eval(&cfg->cpu.curve, cfg->cpu.curve.points[0].temp,
                                 cfg->cpu.pwm_min, cfg->cpu.pwm_max);
        int peri_pwm = curve_eval(&cfg->disk.curve,
                                  cfg->disk.curve.points[0].temp,
                                  cfg->disk.pwm_min, cfg->disk.pwm_max);
        if (fan_template_set(cfg->cpu.fan_cmd, cpu_pwm,
                             cfg->command_timeout, 1) != 0 ||
            fan_template_set(cfg->disk.fan_cmd, peri_pwm,
                             cfg->command_timeout, 1) != 0) {
            return -1;
        }
        if (cfg->restore_on_exit && cfg->restore_cmd) {
            return fan_template_run(cfg->restore_cmd, cfg->command_timeout, 1);
        }
        return 0;
    }
    if (fan_force_full(config_backend(cfg), cfg->command_timeout, 1) != 0) {
        return -1;
    }
    int floor = requested_pwm(cfg, cfg->cpu.curve.points[0].temp,
                              cfg->disk.curve.points[0].temp, 0);
    if (fan_apply_pwm(config_backend(cfg), floor, cfg->command_timeout, 1) !=
        0) {
        return -1;
    }
    return apply_profile_failsafe(cfg, 1);
}

static int control_loop(const config_t *cfg, runtime_state_t *state,
                        int dry_run)
{
    int64_t now = monotonic_sec();
    if (now < 0) {
        return -1;
    }
    int64_t next_cpu = now + cfg->cpu.interval;
    int64_t next_disk = now + cfg->disk.interval;
    int64_t next_rpm = now + cfg->rpm_interval;

    while (!g_should_exit) {
        now = monotonic_sec();
        if (now < 0) {
            return -1;
        }
        const char *failure = NULL;
        int sample_changed = 0;
        if (now >= next_cpu) {
            if (read_cpu(cfg, &state->cpu_temp) != 0) {
                failure = "CPU temperature validation failed";
            } else {
                int urgent = cpu_requested_pwm(cfg, state->cpu_temp);
                if (urgent > state->applied_pwm) {
                    log_info("CPU rise: immediate %d%% -> %d%%",
                             state->applied_pwm, urgent);
                    int rc = apply_target(cfg, state, urgent, dry_run);
                    if (rc < 0) {
                        return -1;
                    }
                    if (rc > 0) {
                        rc = qualify_and_leave_failsafe(cfg, state, dry_run);
                        if (rc != 0) {
                            return rc;
                        }
                        now = monotonic_sec();
                        next_cpu = now + cfg->cpu.interval;
                        next_disk = now + cfg->disk.interval;
                        next_rpm = now + cfg->rpm_interval;
                        continue;
                    }
                }
            }
            next_cpu = now + cfg->cpu.interval;
            sample_changed = 1;
        }
        if (!failure && now >= next_disk) {
            if (read_disks(cfg, &state->disk_temp) != 0) {
                failure = "disk temperature validation failed";
            } else {
                int urgent = disk_requested_pwm(cfg, state->disk_temp);
                if (urgent > state->applied_pwm) {
                    log_info("disk rise: immediate %d%% -> %d%%",
                             state->applied_pwm, urgent);
                    int rc = apply_target(cfg, state, urgent, dry_run);
                    if (rc < 0) {
                        return -1;
                    }
                    if (rc > 0) {
                        rc = qualify_and_leave_failsafe(cfg, state, dry_run);
                        if (rc != 0) {
                            return rc;
                        }
                        now = monotonic_sec();
                        next_cpu = now + cfg->cpu.interval;
                        next_disk = now + cfg->disk.interval;
                        next_rpm = now + cfg->rpm_interval;
                        continue;
                    }
                }
            }
            next_disk = now + cfg->disk.interval;
            sample_changed = 1;
        }
        if (!failure && now >= next_rpm) {
            if (fan_check_rpm(cfg->expected_fans, cfg->fan_min_rpm,
                              cfg->command_timeout, dry_run) != 0) {
                failure = "fan RPM validation failed";
            } else if (fan_verify_state(config_backend(cfg),
                                        state->applied_pwm,
                                        cfg->command_timeout, dry_run) != 0) {
                failure = "fan backend state validation failed";
            }
            next_rpm = now + cfg->rpm_interval;
        }
        if (failure) {
            int rc = enter_fault_recovery(cfg, state, failure, dry_run);
            if (rc != 0) {
                return rc;
            }
            now = monotonic_sec();
            next_cpu = now + cfg->cpu.interval;
            next_disk = now + cfg->disk.interval;
            next_rpm = now + cfg->rpm_interval;
            continue;
        }

        if (sample_changed) {
            int target = requested_pwm(cfg, state->cpu_temp,
                                       state->disk_temp, 0);
            if (target > state->applied_pwm) {
                log_info("temperature rise: immediate %d%% -> %d%%",
                         state->applied_pwm, target);
                int rc = apply_target(cfg, state, target, dry_run);
                if (rc < 0) {
                    return -1;
                }
                if (rc > 0 && qualify_and_leave_failsafe(cfg, state,
                                                         dry_run) != 0) {
                    return -1;
                }
                continue;
            }
        }

        int lower = requested_pwm(cfg, state->cpu_temp, state->disk_temp,
                                  cfg->down_hysteresis);
        if (lower < state->applied_pwm) {
            if (state->down_candidate != lower) {
                state->down_candidate = lower;
                state->down_since = now;
                log_info("possible decrease to %d%%; require %dC hysteresis "
                         "and %ds stability",
                         lower, cfg->down_hysteresis, cfg->down_delay);
            } else if (now - state->down_since >= cfg->down_delay) {
                /* Never lower using cached or partial health information. */
                int health = full_health_sample(cfg, state->applied_pwm, state,
                                                dry_run);
                if (health < 0) {
                    int rc = enter_fault_recovery(
                        cfg, state, "pre-decrease full health sample failed",
                        dry_run);
                    if (rc != 0) {
                        return rc;
                    }
                    continue;
                }
                if (health > 0) {
                    continue;
                }
                int confirmed = requested_pwm(cfg, state->cpu_temp,
                                              state->disk_temp,
                                              cfg->down_hysteresis);
                if (confirmed < state->applied_pwm) {
                    if (g_should_exit) {
                        return 0;
                    }
                    log_info("decrease qualified: %d%% -> %d%%",
                             state->applied_pwm, confirmed);
                    int rc = apply_target(cfg, state, confirmed, dry_run);
                    if (rc < 0) {
                        return -1;
                    }
                    if (rc > 0 && qualify_and_leave_failsafe(cfg, state,
                                                             dry_run) != 0) {
                        return -1;
                    }
                } else {
                    state->down_candidate = -1;
                    state->down_since = 0;
                }
            }
        } else {
            state->down_candidate = -1;
            state->down_since = 0;
        }
        sleep_interruptible(cfg->tick);
    }
    return 0;
}

int main(int argc, const char **argv)
{
    const char *conf_path = IPMIFAND_DEFAULT_CONF;
    int dry_run = 0;
    int show_version = 0;
    int check_config = 0;
    int check_platform = 0;
    const char *service_result = NULL;

    static const char *const usages[] = {"ipmifand [options]", NULL};
    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('c', "config", &conf_path,
                   "configuration file (default: " IPMIFAND_DEFAULT_CONF ")",
                   NULL, 0, 0),
        OPT_BOOLEAN('n', "dry-run", &dry_run,
                    "validate config and log hardware writes without executing",
                    NULL, 0, 0),
        OPT_BOOLEAN('v', "verbose", &log_verbose, "verbose logging",
                    NULL, 0, 0),
        OPT_BOOLEAN('V', "version", &show_version, "print version and exit",
                    NULL, 0, 0),
        OPT_BOOLEAN(0, "check-config", &check_config,
                    "validate configuration without touching hardware",
                    NULL, 0, 0),
        OPT_BOOLEAN(0, "check-platform", &check_platform,
                    "verify configured profile against DMI hardware",
                    NULL, 0, 0),
        OPT_STRING(0, "service-cleanup", &service_result,
                   "apply profile-aware cleanup for a systemd result",
                   NULL, 0, 0),
        OPT_END(),
    };

    struct argparse parser;
    argparse_init(&parser, options, usages, 0);
    argparse_describe(&parser,
                      "\nProfile-driven fail-safe IPMI fan daemon.",
                      NULL);
    (void)argparse_parse(&parser, argc, argv);

    if (show_version) {
        printf("ipmifand %s\n", IPMIFAND_VERSION);
        return 0;
    }
    if (service_result) {
        return service_cleanup(service_result, dry_run) == 0 ? 0 : 1;
    }
    config_t cfg;
    if (config_load(&cfg, conf_path) != 0) {
        config_free(&cfg);
        return 1;
    }
    if (check_config) {
        log_info("configuration valid: %s", conf_path);
        config_free(&cfg);
        return 0;
    }
    if (check_platform) {
        int rc = verify_hardware_profile(cfg.profile, 1);
        config_free(&cfg);
        return rc == 0 ? 0 : 1;
    }
    if (dry_run) {
        int rc = dry_run_once(&cfg);
        config_free(&cfg);
        return rc == 0 ? 0 : 1;
    }

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (verify_hardware_profile(cfg.profile, 0) != 0) {
        config_free(&cfg);
        return 1;
    }
    if (runtime_profile_record(IPMIFAND_RUNTIME_DIR, cfg.profile) != 0) {
        log_err("cannot record active control profile: %s", strerror(errno));
        config_free(&cfg);
        return 1;
    }
    log_info("ipmifand %s starting (profile-driven, config=%s, dry_run=%d)",
             IPMIFAND_VERSION, conf_path, dry_run);
    const profile_descriptor_t *profile = profile_descriptor(cfg.profile);
    if (profile && profile->backend == PROFILE_BACKEND_COMMAND_TEMPLATE) {
        int rc = template_loop(&cfg);
        if (rc == 0 && runtime_profile_clear(IPMIFAND_RUNTIME_DIR) != 0) {
            log_err("could not clear active profile marker: %s",
                    strerror(errno));
            rc = -1;
        }
        config_free(&cfg);
        return rc == 0 ? 0 : 1;
    }
    int result = 1;
    int graceful = 0;
    runtime_state_t state = {
        .cpu_temp = -1,
        .disk_temp = -1,
        .applied_pwm = -1,
        .down_candidate = -1,
        .down_since = 0,
    };

    fan_prepare_local_ipmi(cfg.command_timeout, dry_run);
    if (fan_wait_ready(cfg.ipmi_device, cfg.startup_timeout,
                       cfg.command_timeout, dry_run, &g_should_exit) != 0) {
        graceful = g_should_exit;
        goto shutdown;
    }
    if (establish_failsafe(&cfg, &state, dry_run) != 0) {
        goto shutdown;
    }
    int qualification = qualify_and_leave_failsafe(&cfg, &state, dry_run);
    if (qualification != 0) {
        graceful = g_should_exit;
        goto shutdown;
    }
    result = control_loop(&cfg, &state, dry_run);
    graceful = g_should_exit;

shutdown:
    if (graceful) {
        log_info("graceful shutdown: applying the profile's 100%% fail-safe");
        result = apply_profile_failsafe(&cfg, dry_run) == 0 ? 0 : 1;
    } else if (!graceful) {
        log_err("abnormal exit: retaining the profile marker and attempting "
                "the profile 100%% fail-safe");
        (void)apply_profile_failsafe(&cfg, dry_run);
        result = 1;
    }
    if (result == 0 && runtime_profile_clear(IPMIFAND_RUNTIME_DIR) != 0) {
        log_err("could not clear active profile marker: %s", strerror(errno));
        result = 1;
    }
    config_free(&cfg);
    return result;
}
