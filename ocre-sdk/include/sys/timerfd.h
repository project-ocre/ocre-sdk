/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_SYS_TIMERFD_H
#define OCRE_SYS_TIMERFD_H

/**
 * @file timerfd.h
 * @brief The timerfd of Linux, which WASI does not have
 *
 * The functions work as in Linux. They need the virtual file /dev/timerfd, so create the container with
 * "-D /dev/timerfd=timerfd".
 */

#include <time.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define TFD_NONBLOCK 04000
#define TFD_CLOEXEC 02000000 /**< No effect: a container cannot execute another program */

#define TFD_TIMER_ABSTIME 1
#define TFD_TIMER_CANCEL_ON_SET 2 /**< Not supported: timerfd_settime() fails with EINVAL, as in Linux before 3.0 */

    /**
     * @brief Create a timer, which is not running
     * @param clockid CLOCK_REALTIME or CLOCK_MONOTONIC
     * @param flags TFD_NONBLOCK, TFD_CLOEXEC, both or 0
     * @return File descriptor, or -1 with errno. ENODEV means that the container has no /dev/timerfd.
     */
    int timerfd_create(clockid_t clockid, int flags);

    /**
     * @brief Start or stop a timer
     * @param fd File descriptor of the timer
     * @param flags TFD_TIMER_ABSTIME or 0
     * @param new_value The first time and the interval
     * @param old_value What timerfd_gettime() would return before the change. Can be NULL
     * @return 0, or -1 with errno
     */
    int timerfd_settime(int fd, int flags, const struct itimerspec *new_value, struct itimerspec *old_value);

    /**
     * @brief Get how long it takes until the timer expires, and the interval
     * @param fd File descriptor of the timer
     * @param curr_value Where to store it
     * @return 0, or -1 with errno
     */
    int timerfd_gettime(int fd, struct itimerspec *curr_value);

#ifdef __cplusplus
}
#endif
#endif
