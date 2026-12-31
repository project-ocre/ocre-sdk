/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */

/* The POSIX timers, on top of timerfd. One thread waits for all the timers with SIGEV_THREAD, and calls their functions.
 * WASI has no signals that interrupt a program, so there is no SIGEV_SIGNAL. */

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define MAX_TIMERS 32

struct timer
{
    enum
    {
        FREE,
        USED,
        DELETED, /* The thread still has to close the file */
    } state;
    int fd;
    int overrun;
    void (*function)(union sigval); /* NULL for SIGEV_NONE */
    union sigval value;
};

static struct timer timers[MAX_TIMERS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* Returns NULL if there is no such timer. The lock is needed. */
static struct timer *get_timer(timer_t id)
{
    for (int i = 0; i < MAX_TIMERS; i++)
    {
        if (id == &timers[i] && timers[i].state == USED)
        {
            return &timers[i];
        }
    }

    errno = EINVAL;

    return NULL;
}

#ifdef _REENTRANT

/* This timer expires when the thread has to look at the other ones again. Negative if there is no thread yet. */
static int wake_fd = -1;

static void wake_thread(void)
{
    const struct itimerspec now = {.it_value = {.tv_nsec = 1}};

    timerfd_settime(wake_fd, 0, &now, NULL);
}

/* Call the function of a timer, if it has expired. In the meantime, another thread can have changed or deleted it. */
static void call_function(struct timer *timer)
{
    uint64_t count;
    void (*function)(union sigval) = NULL;
    union sigval value = {0};

    pthread_mutex_lock(&lock);

    if (timer->state == USED && read(timer->fd, &count, sizeof(count)) == sizeof(count))
    {
        timer->overrun = count - 1 < INT_MAX ? count - 1 : INT_MAX;
        function = timer->function;
        value = timer->value;
    }

    pthread_mutex_unlock(&lock);

    if (function)
    {
        function(value);
    }
}

static void *wait_for_timers(void *arg)
{
    (void)arg;

    /* Only this thread closes the files, so it never waits for one that is gone */
    for (;;)
    {
        uint64_t count;
        int waiting[MAX_TIMERS];
        struct pollfd files[MAX_TIMERS + 1];
        int size = 0;

        pthread_mutex_lock(&lock);

        for (int i = 0; i < MAX_TIMERS; i++)
        {
            if (timers[i].state == DELETED)
            {
                close(timers[i].fd);
                timers[i].state = FREE;
            }
            else if (timers[i].state == USED && timers[i].function)
            {
                waiting[size] = i;
                files[size++] = (struct pollfd){.fd = timers[i].fd, .events = POLLIN};
            }
        }

        pthread_mutex_unlock(&lock);

        files[size] = (struct pollfd){.fd = wake_fd, .events = POLLIN};

        if (poll(files, size + 1, -1) < 0)
        {
            /* For example not enough memory. Do not use all the time of the processor. */
            usleep(10000);
            continue;
        }

        read(wake_fd, &count, sizeof(count));

        for (int i = 0; i < size; i++)
        {
            if (files[i].revents)
            {
                call_function(&timers[waiting[i]]);
            }
        }
    }

    return NULL;
}

/* The lock is needed */
static int start_thread(void)
{
    pthread_t thread;

    if (wake_fd >= 0)
    {
        return 0;
    }

    wake_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (wake_fd < 0)
    {
        return -1;
    }

    const int rc = pthread_create(&thread, NULL, wait_for_timers, NULL);
    if (rc)
    {
        close(wake_fd);
        wake_fd = -1;
        errno = rc;
        return -1;
    }

    pthread_detach(thread);

    return 0;
}

#else

static void wake_thread(void)
{
}

static int start_thread(void)
{
    errno = ENOTSUP;

    return -1;
}

#endif

int timer_create(clockid_t clockid, struct sigevent *restrict event, timer_t *restrict id)
{
    int ret = -1;
    struct timer *timer = NULL;

    if (!event || event->sigev_notify == SIGEV_SIGNAL)
    {
        errno = ENOTSUP;
        return -1;
    }

    const bool calls = event->sigev_notify == SIGEV_THREAD;

    if (calls ? !event->sigev_notify_function : event->sigev_notify != SIGEV_NONE)
    {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&lock);

    for (int i = 0; i < MAX_TIMERS && !timer; i++)
    {
        timer = timers[i].state == FREE ? &timers[i] : NULL;
    }

    if (!timer)
    {
        errno = EAGAIN;
        goto finish;
    }

    const int fd = timerfd_create(clockid, TFD_NONBLOCK);
    if (fd < 0)
    {
        goto finish;
    }

    if (calls && start_thread())
    {
        const int error = errno;
        close(fd);
        errno = error;
        goto finish;
    }

    *timer = (struct timer){
        .state = USED,
        .fd = fd,
        .function = calls ? event->sigev_notify_function : NULL,
        .value = event->sigev_value,
    };

    if (calls)
    {
        wake_thread();
    }

    *id = timer;
    ret = 0;

finish:
    pthread_mutex_unlock(&lock);

    return ret;
}

int timer_delete(timer_t id)
{
    pthread_mutex_lock(&lock);

    struct timer *timer = get_timer(id);

    if (timer && timer->function)
    {
        timer->state = DELETED;
        wake_thread();
    }
    else if (timer)
    {
        close(timer->fd);
        timer->state = FREE;
    }

    pthread_mutex_unlock(&lock);

    return timer ? 0 : -1;
}

int timer_settime(timer_t id, int flags, const struct itimerspec *restrict new_value,
                  struct itimerspec *restrict old_value)
{
    pthread_mutex_lock(&lock);

    const struct timer *timer = get_timer(id);
    int ret = -1;

    if (timer && (flags & ~TIMER_ABSTIME))
    {
        errno = EINVAL;
    }
    else if (timer)
    {
        ret = timerfd_settime(timer->fd, flags ? TFD_TIMER_ABSTIME : 0, new_value, old_value);
    }

    pthread_mutex_unlock(&lock);

    return ret;
}

int timer_gettime(timer_t id, struct itimerspec *value)
{
    pthread_mutex_lock(&lock);

    const struct timer *timer = get_timer(id);
    const int ret = timer ? timerfd_gettime(timer->fd, value) : -1;

    pthread_mutex_unlock(&lock);

    return ret;
}

int timer_getoverrun(timer_t id)
{
    pthread_mutex_lock(&lock);

    const struct timer *timer = get_timer(id);
    const int ret = timer ? timer->overrun : -1;

    pthread_mutex_unlock(&lock);

    return ret;
}
