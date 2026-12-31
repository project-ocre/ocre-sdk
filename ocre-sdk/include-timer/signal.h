/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_SIGNAL_H
#define OCRE_SIGNAL_H

/**
 * @file signal.h
 * @brief The header of the C library, and what timer_create() needs, which WASI does not have
 */

#include_next <signal.h>

#include <pthread.h>

/* As in the C library of other systems. SIGEV_SIGNAL is there, but timer_create() does not support it. */

#define SIGEV_SIGNAL 0
#define SIGEV_NONE 1
#define SIGEV_THREAD 2

union sigval
{
    int sival_int;
    void *sival_ptr;
};

struct sigevent
{
    union sigval sigev_value;
    int sigev_signo;
    int sigev_notify;
    void (*sigev_notify_function)(union sigval);
    pthread_attr_t *sigev_notify_attributes; /**< Ignored */
};

#endif
