/* SPDX-License-Identifier: MIT */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "command.h"
#include "cpu_temp.h"
#include "curve.h"
#include "disk_temp.h"
#include "fan.h"
#include "hardware.h"
#include "runtime_profile.h"

static int64_t milliseconds(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return -1;
    }
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int test_curve(void)
{
    curve_t curve = {0};
    if (curve_parse(&curve, "0:34 45:34 50:40 65:100") != 0) {
        return -1;
    }
    int ok = curve_eval(&curve, 47, 34, 100) == 36 &&
             curve_eval(&curve, 99, 34, 100) == 100;
    curve_free(&curve);
    return ok ? 0 : -1;
}

static int test_command(void)
{
    char output[128];
    int status = -1;
    char *const argv[] = {"/bin/sh", "-c", "printf '42\\n'", NULL};
    if (command_capture(argv, output, sizeof(output), 2, &status) != 0 ||
        status != 0 || strcmp(output, "42\n")) {
        return -1;
    }
    int64_t start = milliseconds();
    int rc = command_shell_capture("sleep 3 & wait", output, sizeof(output),
                                   1, &status);
    int64_t elapsed = milliseconds() - start;
    return rc == -2 && elapsed >= 0 && elapsed < 2500 ? 0 : -1;
}

static int test_rpm(void)
{
    char healthy[] =
        "FAN1 | 41h | ok  | 29.1 | 6700 RPM\n"
        "FAN2 | 42h | ok  | 29.2 | 6800 RPM\n"
        "FAN3 | 43h | ok  | 29.3 | 6900 RPM\n"
        "FAN4 | 44h | ok  | 29.4 | 7000 RPM\n"
        "FAN5 | 45h | ok  | 29.5 | 6400 RPM\n"
        "FAN6 | 46h | ok  | 29.6 | 6500 RPM\n"
        "FAN7 | 47h | ok  | 29.7 | 6600 RPM\n"
        "FAN8 | 48h | ok  | 29.8 | 6700 RPM\n"
        "FAN9 | 49h | ns  | 29.9 | No Reading\n";
    if (fan_validate_rpm_output(healthy, 8, 500) != 0) {
        return -1;
    }
    char stalled[] =
        "FAN1 | 41h | ok  | 29.1 | 6700 RPM\n"
        "FAN2 | 42h | ok  | 29.2 | 6800 RPM\n"
        "FAN3 | 43h | ok  | 29.3 | 6900 RPM\n"
        "FAN4 | 44h | ok  | 29.4 | 100 RPM\n"
        "FAN5 | 45h | ok  | 29.5 | 6400 RPM\n"
        "FAN6 | 46h | ok  | 29.6 | 6500 RPM\n"
        "FAN7 | 47h | ok  | 29.7 | 6600 RPM\n"
        "FAN8 | 48h | ok  | 29.8 | 6700 RPM\n";
    if (fan_validate_rpm_output(stalled, 8, 500) == 0) {
        return -1;
    }
    char duplicate[] =
        "FAN1 | 41h | ok  | 29.1 | 6700 RPM\n"
        "FAN1 | 42h | ok  | 29.2 | 6800 RPM\n";
    if (fan_validate_rpm_output(duplicate, 2, 500) == 0) {
        return -1;
    }
    char negative[] = "FAN1 | 41h | ok  | 29.1 | -6700 RPM\n";
    return fan_validate_rpm_output(negative, 1, 500) != 0 ? 0 : -1;
}

static int test_sensors(void)
{
    static const char *const x10_sensors[] = {
        "CPU1 Temp", "CPU2 Temp",
    };
    static const char *const asrock_sensors[] = {"CPU Temp"};
    int found = 0;
    if (cpu_temp_max("printf '44\\n45\\n'", 2, 2, &found) != 45 ||
        found != 2) {
        return -1;
    }
    if (cpu_temp_max("printf 'CPU1 Temp | 44\\nCPU2 Temp | 45\\n'",
                     2, 2, &found) >= 0) {
        return -1;
    }
    if (cpu_temp_max("printf 'CPU Temp | 44\\n'", 0, 2, &found) != 44) {
        return -1;
    }
    char local_ipmi[] =
        "CPU1 Temp        | 43\n"
        "CPU2 Temp        | 45\n";
    if (cpu_temp_parse_local_ipmi(local_ipmi, x10_sensors, 2, &found) != 45 ||
        found != 2 ||
        cpu_temp_local_ipmi(x10_sensors, 2, 2, &found) != 45 || found != 2) {
        return -1;
    }
    char incomplete_ipmi[] = "CPU1 Temp        | 43\n";
    if (cpu_temp_parse_local_ipmi(incomplete_ipmi, x10_sensors, 2,
                                  &found) >= 0) {
        return -1;
    }
    char asrock_ipmi[] = "CPU Temp         | 58\n";
    if (cpu_temp_parse_local_ipmi(asrock_ipmi, asrock_sensors, 1, &found) !=
            58 ||
        found != 1 ||
        cpu_temp_local_ipmi(asrock_sensors, 1, 2, &found) != 58 ||
        found != 1) {
        return -1;
    }
    char duplicate_asrock[] =
        "CPU Temp         | 58\n"
        "CPU Temp         | 59\n";
    if (cpu_temp_parse_local_ipmi(duplicate_asrock, asrock_sensors, 1,
                                  &found) >= 0) {
        return -1;
    }
    int temperature = disk_temp_max(
        "/dev/sda /dev/sdb /dev/sdc /dev/sdd", 4, 2, &found);
    return temperature == 37 && found == 4 ? 0 : -1;
}

static int test_fake_ipmi(void)
{
    if (setenv("FAKE_BACKEND", "x10", 1) != 0 ||
        setenv("FAKE_MODE", "01", 1) != 0 ||
        setenv("FAKE_DUTY", "64", 1) != 0 ||
        fan_force_full(PROFILE_BACKEND_X10DRU_I_PLUS, 2, 0) != 0) {
        return -1;
    }
    if (setenv("FAKE_DUTY", "22", 1) != 0 ||
        fan_apply_pwm(PROFILE_BACKEND_X10DRU_I_PLUS, 34, 2, 0) != 0 ||
        fan_check_rpm(8, 500, 2, 0) != 0) {
        return -1;
    }
    if (setenv("FAKE_BACKEND", "asrock", 1) != 0 ||
        setenv("FAKE_ASROCK_DUTY", "64", 1) != 0 ||
        fan_force_full(PROFILE_BACKEND_X570D4U_2L2T, 2, 0) != 0 ||
        setenv("FAKE_ASROCK_DUTY", "32", 1) != 0 ||
        fan_apply_pwm(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) != 0 ||
        setenv("FAKE_FANS", "6", 1) != 0 ||
        fan_check_rpm(6, 500, 2, 0) != 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "32 32 32 32 32 32 32 32 00 01 1e 32 50 64 0a 63", 1) != 0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) != 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "32 32 32 32 32 32 32 32 32 32 32 32 32 32 32", 1) != 0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "31 32 32 32 32 32 32 32 1e 1e 1e 1e 1e 1e 1e 1e", 1) != 0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "65 32 32 32 32 32 32 32 1e 1e 1e 1e 1e 1e 1e 1e", 1) != 0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "32 32 32 32 32 32 32 32 32 32 32 32 32 32 32 32 32", 1) !=
            0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0) {
        return -1;
    }
    if (setenv("FAKE_ASROCK_READBACK",
               "32 32 32 32 32 32 32 32 1e 1e 1e 1e 1e 1e 1e 65", 1) != 0 ||
        fan_verify_state(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0) {
        return -1;
    }
    if (unsetenv("FAKE_ASROCK_READBACK") != 0 ||
        setenv("FAKE_ASROCK_FAIL_D8", "1", 1) != 0 ||
        fan_apply_pwm(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0 ||
        unsetenv("FAKE_ASROCK_FAIL_D8") != 0 ||
        setenv("FAKE_ASROCK_FAIL_D6", "1", 1) != 0 ||
        fan_apply_pwm(PROFILE_BACKEND_X570D4U_2L2T, 50, 2, 0) == 0 ||
        unsetenv("FAKE_ASROCK_FAIL_D6") != 0) {
        return -1;
    }
    if (unsetenv("FAKE_ASROCK_READBACK") != 0 ||
        unsetenv("FAKE_ASROCK_DUTY") != 0 || unsetenv("FAKE_FANS") != 0) {
        return -1;
    }
    if (unsetenv("FAKE_BACKEND") != 0) {
        return -1;
    }
    return 0;
}

static int test_runtime_profile(void)
{
    char directory[] = "/tmp/ipmifand-profile-test.XXXXXX";
    if (!mkdtemp(directory)) {
        return -1;
    }
    int ok = 0;
    control_profile_t profile = PROFILE_V0_2_COMPAT;
    if (runtime_profile_record(directory,
                               PROFILE_SUPERMICRO_X10DRU_I_PLUS) == 0 &&
        runtime_profile_read(directory, &profile) == 0 &&
        profile == PROFILE_SUPERMICRO_X10DRU_I_PLUS &&
        runtime_profile_record(directory,
                               PROFILE_ASROCKRACK_X570D4U_2L2T) == 0 &&
        runtime_profile_read(directory, &profile) == 0 &&
        profile == PROFILE_ASROCKRACK_X570D4U_2L2T &&
        runtime_profile_record(directory, PROFILE_SUPERMICRO_X10DRC) == 0 &&
        runtime_profile_read(directory, &profile) == 0 &&
        profile == PROFILE_SUPERMICRO_X10DRC &&
        runtime_profile_record(directory, PROFILE_V0_2_COMPAT) == 0 &&
        runtime_profile_read(directory, &profile) == 0 &&
        profile == PROFILE_V0_2_COMPAT &&
        runtime_profile_clear(directory) == 0 &&
        runtime_profile_read(directory, &profile) != 0) {
        ok = 1;
    }
    (void)runtime_profile_clear(directory);
    (void)rmdir(directory);
    return ok ? 0 : -1;
}

static int test_profiles(void)
{
    control_profile_t profile = PROFILE_V0_2_COMPAT;
    const profile_descriptor_t *x10drc =
        profile_descriptor(PROFILE_SUPERMICRO_X10DRC);
    const profile_descriptor_t *x10dru =
        profile_descriptor(PROFILE_SUPERMICRO_X10DRU_I_PLUS);
    const profile_descriptor_t *x570 =
        profile_descriptor(PROFILE_ASROCKRACK_X570D4U_2L2T);
    return profile_parse_config("supermicro_x10drc", &profile) == 0 &&
                   profile == PROFILE_SUPERMICRO_X10DRC &&
                   profile_parse_config("supermicro_x10dru-i+", &profile) ==
                       0 &&
                   profile == PROFILE_SUPERMICRO_X10DRU_I_PLUS &&
                   profile_parse_config("asrockrack_x570d4u-2l2t", &profile) ==
                       0 &&
                   profile == PROFILE_ASROCKRACK_X570D4U_2L2T &&
                   profile_parse_config("unknown_profile", &profile) != 0 &&
                   profile_parse_config("supermicro_x10_unknown", &profile) !=
                       0 &&
                   profile_parse_config("v0.2_compat", &profile) != 0 &&
                   x10drc && x10drc->duty_max == 255 &&
                   x10drc->backend == PROFILE_BACKEND_COMMAND_TEMPLATE &&
                   x10dru && x10dru->duty_max == 100 &&
                   x10dru->backend == PROFILE_BACKEND_X10DRU_I_PLUS &&
                   x10dru->cleanup_command_timeout == 4 &&
                   x10dru->decrease_settle_seconds == 5 &&
                   x10dru->cpu_sensor_count == 2 &&
                   !strcmp(x10dru->cpu_sensors[0], "CPU1 Temp") &&
                   !strcmp(x10dru->cpu_sensors[1], "CPU2 Temp") &&
                   x570 && x570->duty_max == 100 &&
                   x570->backend == PROFILE_BACKEND_X570D4U_2L2T &&
                   x570->minimum_safe_duty == 50 &&
                   x570->minimum_command_timeout == 10 &&
                   x570->maximum_command_timeout == 10 &&
                   x570->cleanup_command_timeout == 10 &&
                   x570->decrease_settle_seconds == 10 &&
                   x570->required_fan_readings == 6 &&
                   x570->cpu_sensor_count == 1 &&
                   !strcmp(x570->cpu_sensors[0], "CPU Temp") &&
                   hardware_identity_matches(PROFILE_SUPERMICRO_X10DRC,
                                             "Supermicro", "X10DRC") &&
                   hardware_identity_matches(
                       PROFILE_SUPERMICRO_X10DRU_I_PLUS, "Supermicro",
                       "X10DRU-i+") &&
                   !hardware_identity_matches(
                       PROFILE_SUPERMICRO_X10DRU_I_PLUS, "Supermicro",
                       "X10DRC") &&
                   hardware_identity_matches(
                       PROFILE_ASROCKRACK_X570D4U_2L2T, "ASRockRack",
                       "X570D4U-2L2T") &&
                   !hardware_identity_matches(
                       PROFILE_ASROCKRACK_X570D4U_2L2T, "Supermicro",
                       "X570D4U-2L2T") &&
                   !hardware_identity_matches(PROFILE_SUPERMICRO_X10DRC,
                                              "ASRockRack",
                                              "X570D4U-2L2T")
               ? 0
               : -1;
}

static int test_dmi_read(void)
{
    char path[] = "/tmp/ipmifand-dmi-test.XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        return -1;
    }
    static const char value[] = "X10DRU-i+\n";
    int ok = write(fd, value, sizeof(value) - 1) ==
             (ssize_t)(sizeof(value) - 1);
    if (close(fd) != 0) {
        ok = 0;
    }
    char observed[32];
    if (!ok || hardware_read_dmi_value(path, observed, sizeof(observed)) != 0 ||
        strcmp(observed, "X10DRU-i+")) {
        ok = 0;
    }
    (void)unlink(path);
    return ok ? 0 : -1;
}

int main(void)
{
    if (test_curve() != 0 || test_command() != 0 || test_rpm() != 0 ||
        test_sensors() != 0 || test_fake_ipmi() != 0 ||
        test_runtime_profile() != 0 || test_profiles() != 0 ||
        test_dmi_read() != 0 ||
        fan_apply_pwm(PROFILE_BACKEND_X10DRU_I_PLUS, 101, 1, 0) == 0 ||
        fan_apply_pwm(PROFILE_BACKEND_COMMAND_TEMPLATE, 50, 1, 0) == 0) {
        fputs("test_core: FAIL\n", stderr);
        return 1;
    }
    puts("test_core: PASS");
    return 0;
}
