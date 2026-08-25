/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "hardware.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

int hardware_read_dmi_value(const char *path, char *value, size_t size)
{
    if (!path || !value || size < 2) {
        errno = EINVAL;
        return -1;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return -1;
    }
    ssize_t length;
    do {
        length = read(fd, value, size - 1);
    } while (length < 0 && errno == EINTR);
    if (length < 0) {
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
        errno = extra_length < 0 ? errno : EOVERFLOW;
        return -1;
    }
    while (length > 0 &&
           (value[length - 1] == '\n' || value[length - 1] == '\r')) {
        length--;
    }
    if (length <= 0) {
        errno = EINVAL;
        return -1;
    }
    value[length] = '\0';
    return 0;
}

int hardware_identity_matches(control_profile_t profile, const char *vendor,
                              const char *board_name)
{
    const profile_descriptor_t *descriptor = profile_descriptor(profile);
    if (!descriptor || !vendor || !board_name ||
        !descriptor->expected_board_vendor ||
        !descriptor->expected_board_name) {
        return 0;
    }
    return !strcasecmp(vendor, descriptor->expected_board_vendor) &&
           !strcasecmp(board_name, descriptor->expected_board_name);
}
