/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_TIME_H
#define OCRE_TIME_H

/**
 * @file time.h
 * @brief The header of the C library, and the POSIX timers, which WASI does not have
 *
 * The functions need the virtual file /dev/timerfd, so create the container with "-D /dev/timerfd=timerfd". The
 * structure sigevent is in signal.h.
 */

#include_next <time.h>

#ifdef __cplusplus
extern "C"
{
#endif

    struct sigevent;

    /**
     * @brief Create a timer, which is not running
     * @param clockid CLOCK_REALTIME or CLOCK_MONOTONIC
     * @param event What happens when it expires: SIGEV_NONE or SIGEV_THREAD. The last one needs a program with threads.
     * @param timer Where to store the timer
     * @return 0, or -1 with errno. ENODEV means that the container has no /dev/timerfd. ENOTSUP is for SIGEV_SIGNAL,
     * which is also the meaning of NULL, and for SIGEV_THREAD without threads. EAGAIN means that there are 32 timers
     * already, and EMFILE that the container has too many open virtual files: each timer is one.
     */
    int timer_create(clockid_t clockid, struct sigevent *__restrict event, timer_t *__restrict timer);

    /**
     * @brief Delete a timer. Its function can still be running after this.
     * @return 0, or -1 with errno
     */
    int timer_delete(timer_t timer);

    /**
     * @brief Start or stop a timer
     * @param timer The timer
     * @param flags TIMER_ABSTIME or 0
     * @param new_value The first time and the interval
     * @param old_value What timer_gettime() would return before the change. Can be NULL
     * @return 0, or -1 with errno
     */
    int timer_settime(timer_t timer, int flags, const struct itimerspec *__restrict new_value,
                      struct itimerspec *__restrict old_value);

    /**
     * @brief Get how long it takes until the timer expires, and the interval
     * @return 0, or -1 with errno
     */
    int timer_gettime(timer_t timer, struct itimerspec *value);

    /**
     * @brief Get how many more times the timer had expired when its function was called the last time
     * @return The number, or -1 with errno
     */
    int timer_getoverrun(timer_t timer);

#ifdef __cplusplus
}
#endif
#endif
