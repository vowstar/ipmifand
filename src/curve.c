/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "curve.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int curve_parse(curve_t *c, const char *spec)
{
    c->points = NULL;
    c->n = 0;

    int cap = 8;
    curve_point_t *pts = calloc((size_t)cap, sizeof(*pts));
    if (!pts) {
        return -1;
    }

    const char *p = spec;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) {
            p++;
        }
        if (!*p) {
            break;
        }

        char *end = NULL;
        errno = 0;
        long t = strtol(p, &end, 10);
        if (errno != 0 || end == p || *end != ':' ||
            t < INT_MIN || t > INT_MAX) {
            free(pts);
            return -1;
        }
        p = end + 1;

        errno = 0;
        long w = strtol(p, &end, 10);
        if (errno != 0 || end == p || w < INT_MIN || w > INT_MAX) {
            free(pts);
            return -1;
        }
        p = end;

        if (c->n == cap) {
            cap *= 2;
            curve_point_t *grown = realloc(pts, (size_t)cap * sizeof(*pts));
            if (!grown) {
                free(pts);
                return -1;
            }
            pts = grown;
        }
        pts[c->n].temp = (int)t;
        pts[c->n].pwm = (int)w;
        c->n++;
    }

    if (c->n < 2) {
        free(pts);
        return -1;
    }

    for (int i = 1; i < c->n; i++) {
        if (pts[i].temp < pts[i - 1].temp) {
            free(pts);
            return -1;
        }
    }

    c->points = pts;
    return 0;
}

int curve_eval(const curve_t *c, int temp, int pwm_min, int pwm_max)
{
    int pwm;

    if (c->n == 0) {
        pwm = pwm_max;
    } else if (temp <= c->points[0].temp) {
        pwm = c->points[0].pwm;
    } else if (temp >= c->points[c->n - 1].temp) {
        pwm = c->points[c->n - 1].pwm;
    } else {
        int i = 1;
        while (i < c->n && c->points[i].temp < temp) {
            i++;
        }
        const curve_point_t *a = &c->points[i - 1];
        const curve_point_t *b = &c->points[i];
        int span = b->temp - a->temp;
        if (span <= 0) {
            pwm = b->pwm;
        } else {
            pwm = a->pwm + (b->pwm - a->pwm) * (temp - a->temp) / span;
        }
    }

    if (pwm < pwm_min) {
        pwm = pwm_min;
    }
    if (pwm > pwm_max) {
        pwm = pwm_max;
    }
    return pwm;
}

void curve_free(curve_t *c)
{
    free(c->points);
    c->points = NULL;
    c->n = 0;
}
