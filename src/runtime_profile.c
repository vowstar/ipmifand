/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "runtime_profile.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int marker_path(char *path, size_t size, const char *directory)
{
    if (!path || !directory || !*directory) {
        return -1;
    }
    int n = snprintf(path, size, "%s/active-profile", directory);
    return n > 0 && (size_t)n < size ? 0 : -1;
}

static int secure_runtime_directory(const char *directory)
{
    if (mkdir(directory, 0700) != 0 && errno != EEXIST) {
        return -1;
    }
    struct stat st;
    if (lstat(directory, &st) != 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0077) != 0) {
        errno = EPERM;
        return -1;
    }
    return 0;
}

static const char *profile_name(control_profile_t profile)
{
    const profile_descriptor_t *descriptor = profile_descriptor(profile);
    return descriptor ? descriptor->name : NULL;
}

static int write_all(int fd, const char *data, size_t length)
{
    size_t offset = 0;
    while (offset < length) {
        ssize_t written = write(fd, data + offset, length - offset);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            return -1;
        }
        offset += (size_t)written;
    }
    return 0;
}

static int read_all(int fd, char *data, size_t length)
{
    size_t offset = 0;
    while (offset < length) {
        ssize_t count = read(fd, data + offset, length - offset);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            if (count == 0) {
                errno = EIO;
            }
            return -1;
        }
        offset += (size_t)count;
    }
    return 0;
}

int runtime_profile_record(const char *directory, control_profile_t profile)
{
    const char *name = profile_name(profile);
    if (!name || secure_runtime_directory(directory) != 0) {
        return -1;
    }
    char marker[PATH_MAX];
    char temporary[PATH_MAX];
    if (marker_path(marker, sizeof(marker), directory) != 0) {
        return -1;
    }
    int n = snprintf(temporary, sizeof(temporary), "%s/.profile.XXXXXX",
                     directory);
    if (n <= 0 || (size_t)n >= sizeof(temporary)) {
        return -1;
    }
    int fd = mkstemp(temporary);
    if (fd < 0) {
        return -1;
    }
    int failed = 0;
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 || fchmod(fd, 0600) != 0) {
        failed = 1;
    }
    char value[64];
    n = snprintf(value, sizeof(value), "%s\n", name);
    if (n <= 0 || (size_t)n >= sizeof(value)) {
        failed = 1;
    }
    size_t length = failed ? 0 : (size_t)n;
    if (failed || write_all(fd, value, length) != 0 || fsync(fd) != 0) {
        failed = 1;
    }
    if (close(fd) != 0) {
        failed = 1;
    }
    if (!failed && rename(temporary, marker) != 0) {
        failed = 1;
    }
    if (failed) {
        (void)unlink(temporary);
        return -1;
    }
    return 0;
}

int runtime_profile_read(const char *directory, control_profile_t *profile)
{
    if (!profile || secure_runtime_directory(directory) != 0) {
        return -1;
    }
    char marker[PATH_MAX];
    if (marker_path(marker, sizeof(marker), directory) != 0) {
        return -1;
    }
    int fd = open(marker, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return -1;
    }
    struct stat st = {0};
    char value[32];
    if (fstat(fd, &st) != 0) {
        int saved_errno = errno;
        (void)close(fd);
        errno = saved_errno;
        return -1;
    }
    if (!S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 0077) != 0) {
        (void)close(fd);
        errno = EPERM;
        return -1;
    }
    if (st.st_size <= 0 || st.st_size >= (off_t)sizeof(value)) {
        (void)close(fd);
        errno = EINVAL;
        return -1;
    }
    size_t length = (size_t)st.st_size;
    if (read_all(fd, value, length) != 0) {
        int saved_errno = errno;
        (void)close(fd);
        errno = saved_errno;
        return -1;
    }
    char extra;
    ssize_t extra_length;
    do {
        extra_length = read(fd, &extra, 1);
    } while (extra_length < 0 && errno == EINTR);
    int saved_errno = errno;
    (void)close(fd);
    errno = saved_errno;
    if (extra_length != 0) {
        if (extra_length > 0) {
            errno = EOVERFLOW;
        }
        return -1;
    }
    value[length] = '\0';
    if (value[length - 1] == '\n') {
        value[length - 1] = '\0';
        if (profile_parse_runtime(value, profile) == 0) {
            return 0;
        }
    }
    errno = EINVAL;
    return -1;
}

int runtime_profile_clear(const char *directory)
{
    char marker[PATH_MAX];
    if (secure_runtime_directory(directory) != 0 ||
        marker_path(marker, sizeof(marker), directory) != 0) {
        return -1;
    }
    if (unlink(marker) != 0 && errno != ENOENT) {
        return -1;
    }
    return 0;
}
