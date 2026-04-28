/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#ifndef IPMIFAND_CURVE_H
#define IPMIFAND_CURVE_H

typedef struct {
    int temp;
    int pwm;
} curve_point_t;

typedef struct {
    curve_point_t *points;
    int n;
} curve_t;

/*
 * Parse a curve spec like "0:8 40:8 45:20 60:70 65:255 70:255".
 * Points must be in non-decreasing temp order. Returns 0 on success.
 */
int curve_parse(curve_t *c, const char *spec);

/*
 * Linear interpolation at `temp`. Below the first point returns its
 * pwm; above the last point returns its pwm. Result is clamped to
 * [pwm_min, pwm_max].
 */
int curve_eval(const curve_t *c, int temp, int pwm_min, int pwm_max);

void curve_free(curve_t *c);

#endif
