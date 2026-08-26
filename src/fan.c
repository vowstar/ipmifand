/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "fan.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "command.h"
#include "ipmi.h"
#include "log.h"

#define IPMI_OUTPUT_SIZE 32768
#define IPMI_WRITE_SETTLE_MSEC 1000

static int64_t monotonic_sec(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return -1;
    }
    return ts.tv_sec;
}

static void load_module(const char *module, int timeout_sec, int dry_run)
{
    if (dry_run) {
        log_info("[dry-run] /sbin/modprobe %s", module);
        return;
    }
    char output[IPMI_OUTPUT_SIZE];
    int status = 0;
    char *const argv[] = {"/sbin/modprobe", (char *)module, NULL};
    int rc = command_capture(argv, output, sizeof(output), timeout_sec,
                             &status);
    if (rc != 0 || status != 0) {
        log_warn("could not load module %s (status=%d): %s", module, status,
                 output[0] ? output : "no output");
    }
}

void fan_prepare_local_ipmi(int timeout_sec, int dry_run)
{
    load_module("ipmi_si", timeout_sec, dry_run);
    load_module("ipmi_devintf", timeout_sec, dry_run);
}

static int parse_raw_byte(const char *output, int *value)
{
    if (!output || !value) {
        return -1;
    }
    while (*output && isspace((unsigned char)*output)) {
        output++;
    }
    errno = 0;
    char *end = NULL;
    long parsed = strtol(output, &end, 16);
    while (end && *end && isspace((unsigned char)*end)) {
        end++;
    }
    if (errno != 0 || end == output || !end || *end != '\0' ||
        parsed < 0 || parsed > 255) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static int parse_raw_vector(const char *output, int *values, size_t count)
{
    if (!output || !values || count == 0) {
        return -1;
    }
    const char *cursor = output;
    for (size_t i = 0; i < count; i++) {
        while (*cursor && isspace((unsigned char)*cursor)) {
            cursor++;
        }
        if (!isxdigit((unsigned char)cursor[0]) ||
            !isxdigit((unsigned char)cursor[1]) ||
            isxdigit((unsigned char)cursor[2])) {
            return -1;
        }
        char token[3] = {cursor[0], cursor[1], '\0'};
        char *end = NULL;
        long value = strtol(token, &end, 16);
        if (!end || *end != '\0' || value < 0 || value > 255) {
            return -1;
        }
        values[i] = (int)value;
        cursor += 2;
        if (*cursor && !isspace((unsigned char)*cursor)) {
            return -1;
        }
    }
    while (*cursor && isspace((unsigned char)*cursor)) {
        cursor++;
    }
    return *cursor == '\0' ? 0 : -1;
}

static int x10_set_mode(int mode, int timeout_sec, int dry_run)
{
    char value[8];
    snprintf(value, sizeof(value), "0x%02x", mode);
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"raw", "0x30", "0x45", "0x01", value, NULL};
    return ipmi_local_capture(args, output, sizeof(output), timeout_sec,
                              dry_run);
}

static int x10_get_mode(int *mode, int timeout_sec, int dry_run)
{
    if (dry_run) {
        *mode = 1;
        return 0;
    }
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"raw", "0x30", "0x45", "0x00", NULL};
    if (ipmi_local_capture(args, output, sizeof(output), timeout_sec,
                           dry_run) != 0 ||
        parse_raw_byte(output, mode) != 0) {
        log_warn("could not read Supermicro fan mode");
        return -1;
    }
    return 0;
}

static int x10_set_zone(int zone, int duty, int timeout_sec, int dry_run)
{
    char zone_hex[8];
    char duty_hex[8];
    snprintf(zone_hex, sizeof(zone_hex), "0x%02x", zone);
    snprintf(duty_hex, sizeof(duty_hex), "0x%02x", duty);
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"raw", "0x30", "0x70", "0x66", "0x01",
                          zone_hex, duty_hex, NULL};
    return ipmi_local_capture(args, output, sizeof(output), timeout_sec,
                              dry_run);
}

static int wait_for_ipmi_write(int dry_run)
{
    if (dry_run) {
        return 0;
    }
    struct timespec remaining = {
        .tv_sec = IPMI_WRITE_SETTLE_MSEC / 1000,
        .tv_nsec = (IPMI_WRITE_SETTLE_MSEC % 1000) * 1000000L,
    };
    while (nanosleep(&remaining, &remaining) != 0) {
        if (errno != EINTR) {
            log_warn("could not wait for asynchronous BMC fan write");
            return -1;
        }
    }
    return 0;
}

/* X10DRU-i+ mode and zone writes overwrite each other until each settles. */
static int x10_write_full_mode_zones(int duty, int timeout_sec, int dry_run)
{
    int failed = 0;
    if (x10_set_mode(1, timeout_sec, dry_run) != 0) {
        failed = 1;
    }
    if (wait_for_ipmi_write(dry_run) != 0) {
        failed = 1;
    }
    if (x10_set_zone(0, duty, timeout_sec, dry_run) != 0) {
        failed = 1;
    }
    if (wait_for_ipmi_write(dry_run) != 0) {
        failed = 1;
    }
    if (x10_set_zone(1, duty, timeout_sec, dry_run) != 0) {
        failed = 1;
    }
    if (wait_for_ipmi_write(dry_run) != 0) {
        failed = 1;
    }
    return failed ? -1 : 0;
}

static int x10_get_zone(int zone, int *duty, int timeout_sec, int dry_run)
{
    if (dry_run) {
        return 0;
    }
    char zone_hex[8];
    snprintf(zone_hex, sizeof(zone_hex), "0x%02x", zone);
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"raw", "0x30", "0x70", "0x66", "0x00",
                          zone_hex, NULL};
    if (ipmi_local_capture(args, output, sizeof(output), timeout_sec,
                           dry_run) != 0 ||
        parse_raw_byte(output, duty) != 0) {
        log_warn("could not read fan zone %d duty", zone);
        return -1;
    }
    if (*duty < 0 || *duty > 100) {
        log_warn("fan zone %d returned invalid X10 duty %d", zone, *duty);
        return -1;
    }
    return 0;
}

int fan_wait_ready(const char *device, int startup_timeout,
                   int command_timeout, int dry_run,
                   const volatile sig_atomic_t *stop)
{
    if (dry_run) {
        return 0;
    }
    int64_t start = monotonic_sec();
    if (start < 0) {
        return -1;
    }
    int announced = 0;
    while (!stop || !*stop) {
        int device_ready = device && access(device, R_OK | W_OK) == 0;
        if (device_ready) {
            char output[IPMI_OUTPUT_SIZE];
            char *const args[] = {"mc", "info", NULL};
            if (ipmi_local_capture(args, output, sizeof(output),
                                   command_timeout, 0) == 0) {
                log_info("local BMC ready through %s", device);
                return 0;
            }
        }
        int64_t now = monotonic_sec();
        if (now < 0 || now - start >= startup_timeout) {
            log_err("local BMC did not become ready within %ds", startup_timeout);
            return -1;
        }
        if (!announced) {
            log_info("waiting for local BMC device %s (no network dependency)",
                     device ? device : "(unset)");
            announced = 1;
        }
        sleep(1);
    }
    return -1;
}

static int x10_verify_pwm(int expected_duty, int timeout_sec, int dry_run)
{
    if (expected_duty < 0 || expected_duty > 100) {
        log_err("refusing invalid Supermicro X10 duty %d (valid 0..100)",
                expected_duty);
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] verify both zones at %d%%", expected_duty);
        return 0;
    }
    int zone0 = -1;
    int zone1 = -1;
    int rc0 = x10_get_zone(0, &zone0, timeout_sec, 0);
    int rc1 = x10_get_zone(1, &zone1, timeout_sec, 0);
    if (rc0 != 0 || rc1 != 0 || zone0 != expected_duty ||
        zone1 != expected_duty) {
        log_warn("fan duty readback mismatch: expected=%d zone0=%d zone1=%d",
                 expected_duty, zone0, zone1);
        return -1;
    }
    return 0;
}

static int x10_verify_full_mode(int timeout_sec, int dry_run)
{
    if (dry_run) {
        log_info("[dry-run] verify BMC Full fan mode");
        return 0;
    }
    int mode = -1;
    if (x10_get_mode(&mode, timeout_sec, 0) != 0 || mode != 1) {
        log_warn("fan mode mismatch: expected Full(1), got %d", mode);
        return -1;
    }
    return 0;
}

static int x10_apply_pwm(int duty, int timeout_sec, int dry_run)
{
    if (duty < 0 || duty > 100) {
        log_err("refusing invalid Supermicro X10 duty %d (valid 0..100)", duty);
        return -1;
    }
    if (x10_write_full_mode_zones(duty, timeout_sec, dry_run) != 0) {
        return -1;
    }
    if (x10_verify_full_mode(timeout_sec, dry_run) != 0) {
        return -1;
    }
    if (x10_verify_pwm(duty, timeout_sec, dry_run) != 0) {
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] would apply and verify both fan zones at %d%%",
                 duty);
    } else {
        log_info("both fan zones applied and verified at %d%%", duty);
    }
    return 0;
}

static int x10_force_full(int timeout_sec, int dry_run)
{
    int failed = x10_write_full_mode_zones(100, timeout_sec, dry_run) != 0;
    if (!dry_run) {
        if (x10_verify_full_mode(timeout_sec, 0) != 0) {
            failed = 1;
        }
        if (x10_verify_pwm(100, timeout_sec, 0) != 0) {
            failed = 1;
        }
    }
    if (failed) {
        log_err("could not establish verified Full mode and 100%% on both zones");
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] would establish Full mode with both zones at "
                 "100%%");
    } else {
        log_info("fail-safe established: Full mode, zone0=100%%, zone1=100%%");
    }
    return 0;
}

#define ASROCKRACK_FAN_SLOTS 16
#define ASROCKRACK_VERIFIED_DUTY_SLOTS 8

static int asrockrack_set_vector(const char *command, int value,
                                 int timeout_sec, int dry_run)
{
    char encoded[ASROCKRACK_FAN_SLOTS][8];
    char *args[ASROCKRACK_FAN_SLOTS + 4] = {
        "raw", "0x3a", (char *)command,
    };
    for (size_t i = 0; i < ASROCKRACK_FAN_SLOTS; i++) {
        snprintf(encoded[i], sizeof(encoded[i]), "0x%02x", value);
        args[i + 3] = encoded[i];
    }
    args[ASROCKRACK_FAN_SLOTS + 3] = NULL;
    char output[IPMI_OUTPUT_SIZE];
    return ipmi_local_capture(args, output, sizeof(output), timeout_sec,
                              dry_run);
}

static int asrockrack_set_manual(int timeout_sec, int dry_run)
{
    return asrockrack_set_vector("0xd8", 1, timeout_sec, dry_run);
}

static int asrockrack_set_duty(int duty, int timeout_sec, int dry_run)
{
    return asrockrack_set_vector("0xd6", duty, timeout_sec, dry_run);
}

static int asrockrack_verify_duty(int expected_duty, int timeout_sec,
                                  int dry_run)
{
    if (dry_run) {
        log_info("[dry-run] would verify the first 8 ASRock Rack duty "
                 "values at %d%% and range-check all 16 values",
                 expected_duty);
        return 0;
    }
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"raw", "0x3a", "0xda", NULL};
    if (ipmi_local_capture(args, output, sizeof(output), timeout_sec, 0) != 0) {
        return -1;
    }
    int duties[ASROCKRACK_FAN_SLOTS];
    if (parse_raw_vector(output, duties, ASROCKRACK_FAN_SLOTS) != 0) {
        log_warn("ASRock Rack duty readback was not exactly 16 hex bytes");
        return -1;
    }
    for (size_t i = 0; i < ASROCKRACK_VERIFIED_DUTY_SLOTS; i++) {
        if (duties[i] != expected_duty) {
            log_warn("ASRock Rack duty slot %zu mismatch: expected=%d got=%d",
                     i + 1, expected_duty, duties[i]);
            return -1;
        }
    }
    for (size_t i = ASROCKRACK_VERIFIED_DUTY_SLOTS;
         i < ASROCKRACK_FAN_SLOTS; i++) {
        if (duties[i] > 100) {
            log_warn("ASRock Rack non-authoritative duty value %zu is out of "
                     "range: %d", i + 1, duties[i]);
            return -1;
        }
    }
    return 0;
}

static int asrockrack_apply_pwm(int duty, int timeout_sec, int dry_run)
{
    int failed = 0;
    if (asrockrack_set_manual(timeout_sec, dry_run) != 0) {
        failed = 1;
    }
    if (wait_for_ipmi_write(dry_run) != 0) {
        failed = 1;
    }
    if (asrockrack_set_duty(duty, timeout_sec, dry_run) != 0) {
        failed = 1;
    }
    if (wait_for_ipmi_write(dry_run) != 0) {
        failed = 1;
    }
    if (failed ||
        asrockrack_verify_duty(duty, timeout_sec, dry_run) != 0) {
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] would request ASRock Rack manual mode and verify "
                 "the first 8 firmware-reported duty values at %d%%",
                 duty);
    } else {
        log_info("ASRock Rack manual-mode request accepted; first 8 "
                 "firmware-reported duty values verified at %d%%", duty);
        log_dbg("independent ASRock Rack mode readback is unavailable on the "
                "validated X570D4U-2L2T firmware");
    }
    return 0;
}

static int asrockrack_force_full(int timeout_sec, int dry_run)
{
    if (asrockrack_apply_pwm(100, timeout_sec, dry_run) != 0) {
        log_err("could not establish ASRock Rack 100%% duty fail-safe");
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] would establish the ASRock Rack 100%% fail-safe");
    } else {
        log_info("fail-safe established: manual-mode request accepted, first "
                 "8 firmware-reported duty values verified at 100%%");
    }
    return 0;
}

static int x10_verify_state(int duty, int timeout_sec, int dry_run)
{
    if (x10_verify_full_mode(timeout_sec, dry_run) != 0) {
        return -1;
    }
    return x10_verify_pwm(duty, timeout_sec, dry_run);
}

typedef struct {
    profile_backend_t backend;
    const char *name;
    int (*apply)(int duty, int timeout_sec, int dry_run);
    int (*verify)(int duty, int timeout_sec, int dry_run);
    int (*force_full)(int timeout_sec, int dry_run);
} fan_backend_ops_t;

static const fan_backend_ops_t fan_backends[] = {
    {
        .backend = PROFILE_BACKEND_X10DRU_I_PLUS,
        .name = "supermicro_x10dru-i+",
        .apply = x10_apply_pwm,
        .verify = x10_verify_state,
        .force_full = x10_force_full,
    },
    {
        .backend = PROFILE_BACKEND_X570D4U_2L2T,
        .name = "asrockrack_x570d4u-2l2t",
        .apply = asrockrack_apply_pwm,
        .verify = asrockrack_verify_duty,
        .force_full = asrockrack_force_full,
    },
};

static const fan_backend_ops_t *fan_backend_ops(profile_backend_t backend)
{
    for (size_t i = 0; i < sizeof(fan_backends) / sizeof(fan_backends[0]);
         i++) {
        if (fan_backends[i].backend == backend) {
            return &fan_backends[i];
        }
    }
    return NULL;
}

int fan_apply_pwm(profile_backend_t backend, int duty, int timeout_sec,
                  int dry_run)
{
    const fan_backend_ops_t *ops = fan_backend_ops(backend);
    if (!ops || duty < 0 || duty > 100) {
        log_err("refusing invalid local fan backend or duty %d", duty);
        return -1;
    }
    return ops->apply(duty, timeout_sec, dry_run);
}

int fan_verify_state(profile_backend_t backend, int expected_duty,
                     int timeout_sec, int dry_run)
{
    const fan_backend_ops_t *ops = fan_backend_ops(backend);
    if (!ops || expected_duty < 0 || expected_duty > 100) {
        log_err("refusing invalid local fan backend or duty %d",
                expected_duty);
        return -1;
    }
    return ops->verify(expected_duty, timeout_sec, dry_run);
}

int fan_force_full(profile_backend_t backend, int timeout_sec, int dry_run)
{
    const fan_backend_ops_t *ops = fan_backend_ops(backend);
    if (!ops) {
        log_err("profile backend has no built-in fan fail-safe");
        return -1;
    }
    log_dbg("applying %s fail-safe", ops->name);
    return ops->force_full(timeout_sec, dry_run);
}

static int rpm_before_marker(const char *line, const char *marker, int *rpm)
{
    const char *end = marker;
    while (end > line && isspace((unsigned char)end[-1])) {
        end--;
    }
    const char *start = end;
    while (start > line &&
           (isdigit((unsigned char)start[-1]) || start[-1] == '.')) {
        start--;
    }
    if (start > line && (start[-1] == '-' || start[-1] == '+')) {
        start--;
    }
    if (start == end) {
        return -1;
    }
    char *parsed_end = NULL;
    double value = strtod(start, &parsed_end);
    if (parsed_end != end || value < 0 || value > 100000) {
        return -1;
    }
    *rpm = (int)value;
    return 0;
}

static int sdr_status_ok(const char *line)
{
    const char *first = strchr(line, '|');
    const char *second = first ? strchr(first + 1, '|') : NULL;
    const char *third = second ? strchr(second + 1, '|') : NULL;
    if (!second || !third) {
        return 0;
    }
    const char *start = second + 1;
    while (start < third && isspace((unsigned char)*start)) {
        start++;
    }
    const char *end = third;
    while (end > start && isspace((unsigned char)end[-1])) {
        end--;
    }
    size_t length = (size_t)(end - start);
    if (length != 2) {
        return 0;
    }
    return !strncasecmp(start, "ok", length);
}

static int sdr_sensor_name(const char *line, char *name, size_t size)
{
    const char *separator = strchr(line, '|');
    if (!separator || !name || size == 0) {
        return -1;
    }
    const char *start = line;
    while (start < separator && isspace((unsigned char)*start)) {
        start++;
    }
    const char *end = separator;
    while (end > start && isspace((unsigned char)end[-1])) {
        end--;
    }
    size_t length = (size_t)(end - start);
    if (length == 0 || length >= size) {
        return -1;
    }
    memcpy(name, start, length);
    name[length] = '\0';
    return 0;
}

int fan_validate_rpm_output(char *output, int expected_fans, int min_rpm)
{
    if (!output || expected_fans <= 0 || expected_fans > 64) {
        return -1;
    }
    int count = 0;
    int unhealthy = 0;
    char seen[64][64] = {{0}};
    char *saveptr = NULL;
    for (char *line = strtok_r(output, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        char *marker = strcasestr(line, "RPM");
        if (!marker) {
            continue;
        }
        int rpm = -1;
        int status_ok = sdr_status_ok(line);
        char name[64];
        if (sdr_sensor_name(line, name, sizeof(name)) != 0) {
            status_ok = 0;
        } else {
            for (int i = 0; i < count && i < 64; i++) {
                if (!strcmp(seen[i], name)) {
                    log_warn("duplicate fan sensor reading: %s", name);
                    status_ok = 0;
                }
            }
            if (count < 64) {
                strcpy(seen[count], name);
            }
        }
        if (rpm_before_marker(line, marker, &rpm) != 0) {
            status_ok = 0;
        }
        count++;
        log_dbg("fan reading %d: rpm=%d status_ok=%d", count, rpm, status_ok);
        if (!status_ok || rpm < min_rpm) {
            unhealthy = 1;
            log_warn("unhealthy fan reading: %s", line);
        }
    }
    if (count != expected_fans || unhealthy) {
        log_warn("fan RPM validation failed: found=%d expected=%d minimum=%d",
                 count, expected_fans, min_rpm);
        return -1;
    }
    return 0;
}

int fan_check_rpm(int expected_fans, int min_rpm, int timeout_sec,
                  int dry_run)
{
    if (dry_run) {
        log_info("[dry-run] require %d fans >= %d RPM", expected_fans, min_rpm);
        return 0;
    }
    char output[IPMI_OUTPUT_SIZE];
    char *const args[] = {"sdr", "type", "Fan", NULL};
    if (ipmi_local_capture(args, output, sizeof(output), timeout_sec, 0) != 0) {
        return -1;
    }
    return fan_validate_rpm_output(output, expected_fans, min_rpm);
}

int fan_template_run(const char *command, int timeout_sec, int dry_run)
{
    if (!command || !*command) {
        return -1;
    }
    if (dry_run) {
        log_info("[dry-run] %s", command);
        return 0;
    }
    char output[IPMI_OUTPUT_SIZE];
    int status = 0;
    int rc = command_shell_capture(command, output, sizeof(output),
                                   timeout_sec, &status);
    if (rc == -2) {
        log_warn("command-template operation timed out after %ds", timeout_sec);
        return -1;
    }
    if (rc != 0 || status != 0) {
        log_warn("command-template operation failed (status=%d): %s", status,
                 output[0] ? output : "no output");
        return -1;
    }
    return 0;
}

int fan_template_set(const char *cmd_template, int pwm, int timeout_sec,
                     int dry_run)
{
    if (!cmd_template || pwm < 0 || pwm > 255) {
        return -1;
    }
    char command[1024];
    int written = snprintf(command, sizeof(command), cmd_template, pwm);
    if (written < 0 || (size_t)written >= sizeof(command)) {
        log_warn("command-template fan operation is too long");
        return -1;
    }
    return fan_template_run(command, timeout_sec, dry_run);
}
