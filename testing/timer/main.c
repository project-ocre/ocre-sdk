/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/* Test of the POSIX timers. Except for the parts for WASI, it also passes on Linux without Ocre. It needs
 * "-D /dev/timerfd=timerfd". The exit code is 0 if everything works. Without threads, it only tests SIGEV_NONE. */

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition)                                                              \
    do                                                                                \
    {                                                                                 \
        if (!(condition))                                                             \
        {                                                                             \
            fprintf(stderr, "line %d: %s (errno %d)\n", __LINE__, #condition, errno); \
            return 1;                                                                 \
        }                                                                             \
    } while (0)

#define FAILS(call, error) (errno = 0, (call) == -1 && errno == (error))
#define MS 1000000

static int64_t now(clockid_t clock)
{
    struct timespec time;

    clock_gettime(clock, &time);

    return (int64_t)time.tv_sec * 1000 + time.tv_nsec / MS;
}

/* In milliseconds */
static int set(timer_t timer, int flags, int64_t first, int64_t interval)
{
    const struct itimerspec value = {
        .it_value = {.tv_sec = first / 1000, .tv_nsec = first % 1000 * MS},
        .it_interval = {.tv_sec = interval / 1000, .tv_nsec = interval % 1000 * MS},
    };

    return timer_settime(timer, flags, &value, NULL);
}

static int test_none(clockid_t clock)
{
    timer_t timer;
    struct itimerspec value;
    struct sigevent event = {.sigev_notify = SIGEV_NONE};

    CHECK(!timer_create(clock, &event, &timer));
    CHECK(!timer_gettime(timer, &value));
    CHECK(!value.it_value.tv_sec && !value.it_value.tv_nsec && !value.it_interval.tv_sec);

    value = (struct itimerspec){.it_value = {.tv_sec = 100}, .it_interval = {.tv_sec = 7, .tv_nsec = 5}};
    CHECK(!timer_settime(timer, 0, &value, NULL));
    CHECK(!timer_gettime(timer, &value));
    CHECK(value.it_value.tv_sec == 99 || value.it_value.tv_sec == 100);
    CHECK(value.it_interval.tv_sec == 7 && value.it_interval.tv_nsec == 5);

    /* The value before is returned, and an absolute time is relative again */
    struct itimerspec old;
    value = (struct itimerspec){.it_value = {.tv_sec = now(clock) / 1000 + 50}};
    CHECK(!timer_settime(timer, TIMER_ABSTIME, &value, &old));
    CHECK(old.it_interval.tv_sec == 7 && old.it_value.tv_sec >= 90);
    CHECK(!timer_gettime(timer, &value));
    CHECK(value.it_value.tv_sec >= 45 && value.it_value.tv_sec <= 50 && !value.it_interval.tv_sec);

    /* It expires, and nobody has to look at it */
    CHECK(!set(timer, 0, 20, 0));
    usleep(60000);
    CHECK(!timer_gettime(timer, &value));
    CHECK(!value.it_value.tv_sec && !value.it_value.tv_nsec);
    CHECK(timer_getoverrun(timer) == 0);

    value = (struct itimerspec){.it_value = {.tv_nsec = 1000000000}};
    CHECK(FAILS(timer_settime(timer, 0, &value, NULL), EINVAL));
    CHECK(!timer_delete(timer));

    return 0;
}

static int test_errors(void)
{
    timer_t timer;
    struct sigevent event = {.sigev_notify = 77};

    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, &event, &timer), EINVAL));

#ifdef __wasi__
    struct itimerspec value = {0};
    timer_t all[33];
    int count = 0;

    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, NULL, &timer), ENOTSUP));
    event.sigev_notify = SIGEV_SIGNAL;
    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, &event, &timer), ENOTSUP));
    event.sigev_notify = SIGEV_THREAD;
    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, &event, &timer), EINVAL));

    event.sigev_notify = SIGEV_NONE;
    CHECK(FAILS(timer_create(NULL, &event, &timer), EINVAL));
    CHECK(!timer_create(CLOCK_MONOTONIC, &event, &timer));
    CHECK(FAILS(timer_settime(timer, 1 << 20, &value, NULL), EINVAL));
    CHECK(!timer_delete(timer));
    CHECK(FAILS(timer_delete(timer), EINVAL));
    CHECK(FAILS(timer_settime(timer, 0, &value, NULL), EINVAL));
    CHECK(FAILS(timer_gettime(timer, &value), EINVAL));
    CHECK(FAILS(timer_getoverrun(timer), EINVAL));
    CHECK(FAILS(timer_delete(NULL), EINVAL));

    /* As many as there can be, and then again */
    for (int i = 0; i < 2; i++)
    {
        for (count = 0; count < 33 && !timer_create(CLOCK_MONOTONIC, &event, &all[count]); count++)
        {
        }
        CHECK(count == 32 && errno == EAGAIN);
        while (count)
        {
            CHECK(!timer_delete(all[--count]));
        }
    }
#endif

    return 0;
}

#ifndef _REENTRANT
static void never_called(union sigval value)
{
    (void)value;
}
#else

/* What the functions of the timers have seen */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int calls[2];
static bool held; /* The function does not return as long as this is true */

static void count_call(union sigval value)
{
    pthread_mutex_lock(&lock);
    calls[value.sival_int]++;
    pthread_cond_broadcast(&changed);
    while (held)
    {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);
}

static int get_calls(int number)
{
    pthread_mutex_lock(&lock);
    const int count = calls[number];
    pthread_mutex_unlock(&lock);

    return count;
}

/* Returns false if this takes more than 10 seconds */
static bool wait_for_calls(int number, int count)
{
    int rc = 0;
    struct timespec end;

    clock_gettime(CLOCK_REALTIME, &end);
    end.tv_sec += 10;

    pthread_mutex_lock(&lock);
    while (calls[number] < count && !rc)
    {
        rc = pthread_cond_timedwait(&changed, &lock, &end);
    }
    pthread_mutex_unlock(&lock);

    return !rc;
}

static void hold(bool value)
{
    pthread_mutex_lock(&lock);
    held = value;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

static int test_thread(clockid_t clock)
{
    timer_t one, two;
    struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = count_call};

    calls[0] = calls[1] = 0;

    CHECK(!timer_create(clock, &event, &one));
    event.sigev_value.sival_int = 1;
    CHECK(!timer_create(clock, &event, &two));

    /* Once. The other one is not running. */
    int64_t start = now(CLOCK_MONOTONIC);
    CHECK(!set(one, 0, 100, 0));
    CHECK(wait_for_calls(0, 1));
    CHECK(now(CLOCK_MONOTONIC) - start >= 99);
    CHECK(timer_getoverrun(one) == 0);
    usleep(150000);
    CHECK(get_calls(0) == 1 && get_calls(1) == 0);

    /* An absolute time, and then again and again. Each function gets its own value. */
    start = now(CLOCK_MONOTONIC);
    CHECK(!set(two, TIMER_ABSTIME, now(clock) + 100, 30));
    CHECK(wait_for_calls(1, 4));
    CHECK(now(CLOCK_MONOTONIC) - start >= 98 + 3 * 30);
    CHECK(get_calls(0) == 1);

    /* Stop. A call that has already begun can still end. */
    CHECK(!set(two, 0, 0, 0));
    usleep(50000);
    int count = get_calls(1);
    usleep(150000);
    CHECK(get_calls(1) == count);

    /* A new time replaces the one before */
    CHECK(!set(one, 0, 100000, 0));
    CHECK(!set(one, 0, 20, 0));
    CHECK(wait_for_calls(0, 2));

    CHECK(!timer_delete(one));

    /* After the timer is deleted, there are no more calls */
    CHECK(!set(two, 0, 10, 10));
    CHECK(wait_for_calls(1, count + 2));
    CHECK(!timer_delete(two));
    usleep(50000);
    count = get_calls(1);
    usleep(100000);
    CHECK(get_calls(1) == count);

    return 0;
}

static int test_slow_function(void)
{
    timer_t timer;
    struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = count_call};

    calls[0] = 0;
    hold(true);
    CHECK(!timer_create(CLOCK_MONOTONIC, &event, &timer));
    CHECK(!set(timer, 0, 10, 20));
    CHECK(wait_for_calls(0, 1));

    /* It has expired at least 5 times since the first call. With one thread for all, this is one call. */
    usleep(120000);
#ifdef __wasi__
    CHECK(get_calls(0) == 1);
    hold(false);
    CHECK(wait_for_calls(0, 2));
    CHECK(!set(timer, 0, 0, 0));
#endif
    hold(false);
    CHECK(!timer_delete(timer));

    return 0;
}

#ifdef __wasi__
static timer_t to_delete;

static void delete_itself(union sigval value)
{
    timer_delete(to_delete);
    count_call(value);
}

/* The timers that are deleted while the function of another one runs are free again after it */
static int test_delete(void)
{
    timer_t timer, all[33];
    int count = 0;
    struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = delete_itself};

    calls[0] = 0;
    CHECK(!timer_create(CLOCK_MONOTONIC, &event, &to_delete));
    hold(true);
    CHECK(!set(to_delete, 0, 10, 10));
    CHECK(wait_for_calls(0, 1));

    event.sigev_notify_function = count_call;
    while (count < 33 && !timer_create(CLOCK_MONOTONIC, &event, &all[count]))
    {
        count++;
    }
    CHECK(count == 31 && errno == EAGAIN);
    while (count)
    {
        CHECK(!timer_delete(all[--count]));
    }
    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, &event, &timer), EAGAIN));
    hold(false);

    /* The thread has to run for this */
    for (int i = 0; i < 1000 && timer_create(CLOCK_MONOTONIC, &event, &timer); i++)
    {
        usleep(10000);
    }
    CHECK(!set(timer, 0, 10, 0));
    CHECK(wait_for_calls(0, 2));
    CHECK(!timer_delete(timer));

    return 0;
}
#endif
#endif

int main(void)
{
    CHECK(!test_none(CLOCK_MONOTONIC));
    CHECK(!test_none(CLOCK_REALTIME));
    CHECK(!test_errors());

#ifdef _REENTRANT
    CHECK(!test_thread(CLOCK_MONOTONIC));
    CHECK(!test_thread(CLOCK_REALTIME));
    CHECK(!test_slow_function());
#ifdef __wasi__
    CHECK(!test_delete());
#endif
    printf("POSIX timers work\n");
#else
    timer_t timer;
    struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = never_called};
    CHECK(FAILS(timer_create(CLOCK_MONOTONIC, &event, &timer), ENOTSUP));
    printf("POSIX timers work, without threads\n");
#endif

    return 0;
}
