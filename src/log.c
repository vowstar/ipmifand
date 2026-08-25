/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

int log_verbose = 0;

static void emit(FILE *out, const char *level, const char *fmt, va_list ap)
{
    if (!fmt) {
        return;
    }
    char ts[32];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);

    fprintf(out, "%s [%s] ", ts, level);
    vfprintf(out, fmt, ap);
    fputc('\n', out);
    fflush(out);
}

void log_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(stdout, "info", fmt, ap);
    va_end(ap);
}

void log_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(stderr, "warn", fmt, ap);
    va_end(ap);
}

void log_err(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    emit(stderr, "err ", fmt, ap);
    va_end(ap);
}

void log_dbg(const char *fmt, ...)
{
    if (!log_verbose) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    emit(stdout, "dbg ", fmt, ap);
    va_end(ap);
}
