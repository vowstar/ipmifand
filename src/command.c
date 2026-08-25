/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>
 */

#include "command.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int64_t monotonic_msec(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return -1;
    }
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void append_output(int fd, char *out, size_t out_size, size_t *used,
                          int *eof)
{
    char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n > 0) {
            if (out_size > 0 && *used < out_size - 1) {
                size_t room = out_size - 1 - *used;
                size_t copy = (size_t)n < room ? (size_t)n : room;
                memcpy(out + *used, buf, copy);
                *used += copy;
                out[*used] = '\0';
            }
            continue;
        }
        if (n == 0) {
            *eof = 1;
        }
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK &&
            errno != EINTR) {
            *eof = 1;
        }
        return;
    }
}

int command_capture(char *const argv[], char *out, size_t out_size,
                    int timeout_sec, int *child_status)
{
    if (!argv || !argv[0] || timeout_sec <= 0 || !child_status) {
        return -1;
    }
    if (out_size > 0) {
        if (!out) {
            return -1;
        }
        out[0] = '\0';
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        close(pipefd[0]);
        (void)setpgid(0, 0);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0 ||
            dup2(pipefd[1], STDERR_FILENO) < 0) {
            _exit(126);
        }
        close(pipefd[1]);
        execvp(argv[0], argv);
        _exit(errno == ENOENT ? 127 : 126);
    }

    close(pipefd[1]);
    (void)setpgid(pid, pid);
    int flags = fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    }

    size_t used = 0;
    int eof = 0;
    int status = 0;
    int64_t start = monotonic_msec();
    if (start < 0) {
        (void)kill(-pid, SIGKILL);
        (void)kill(pid, SIGKILL);
        (void)waitpid(pid, &status, 0);
        close(pipefd[0]);
        return -1;
    }
    int64_t deadline = start + (int64_t)timeout_sec * 1000;

    for (;;) {
        append_output(pipefd[0], out, out_size, &used, &eof);
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            break;
        }
        if (w < 0 && errno != EINTR) {
            (void)kill(-pid, SIGKILL);
            (void)kill(pid, SIGKILL);
            (void)waitpid(pid, &status, 0);
            close(pipefd[0]);
            return -1;
        }

        int64_t now = monotonic_msec();
        if (now < 0 || now >= deadline) {
            (void)kill(-pid, SIGKILL);
            (void)kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            append_output(pipefd[0], out, out_size, &used, &eof);
            close(pipefd[0]);
            *child_status = 128 + SIGKILL;
            return -2;
        }

        int wait_ms = (int)(deadline - now);
        if (wait_ms > 100) {
            wait_ms = 100;
        }
        struct pollfd pfd = {
            .fd = pipefd[0],
            .events = POLLIN | POLLHUP,
        };
        (void)poll(&pfd, 1, wait_ms);
    }

    /* A shell command must not leave background grandchildren behind. */
    (void)kill(-pid, SIGKILL);
    append_output(pipefd[0], out, out_size, &used, &eof);
    close(pipefd[0]);
    if (WIFEXITED(status)) {
        *child_status = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        *child_status = 128 + WTERMSIG(status);
    } else {
        *child_status = 125;
    }
    return 0;
}

int command_shell_capture(const char *command, char *out, size_t out_size,
                          int timeout_sec, int *child_status)
{
    if (!command || !*command) {
        return -1;
    }
    char *const argv[] = {"/bin/sh", "-c", (char *)command, NULL};
    return command_capture(argv, out, out_size, timeout_sec, child_status);
}
