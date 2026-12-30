/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/* Test of the functions for timerfd. Except for the parts for WASI, it also passes on Linux without Ocre. It needs
 * "-D /dev/timerfd=timerfd". The exit code is 0 if everything works. */

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/timerfd.h>
#include <unistd.h>

#if defined(__wasi__) && defined(_REENTRANT)
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <sys/stat.h>
#define TEST_THREADS
#endif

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
static struct itimerspec times(int64_t first, int64_t interval)
{
    return (struct itimerspec){
        .it_value = {.tv_sec = first / 1000, .tv_nsec = first % 1000 * MS},
        .it_interval = {.tv_sec = interval / 1000, .tv_nsec = interval % 1000 * MS},
    };
}

static int set(int fd, int flags, int64_t first, int64_t interval)
{
    const struct itimerspec value = times(first, interval);

    return timerfd_settime(fd, flags, &value, NULL);
}

static int test_clock(clockid_t clock)
{
    uint64_t count = 0;
    struct itimerspec value, old;

    int fd = timerfd_create(clock, TFD_NONBLOCK | TFD_CLOEXEC);
    CHECK(fd >= 0);
    struct pollfd pfd = {.fd = fd, .events = POLLIN};

    /* Not running */
    CHECK(FAILS(read(fd, &count, sizeof(count)), EAGAIN));
    CHECK(poll(&pfd, 1, 20) == 0);
    CHECK(!timerfd_gettime(fd, &value));
    CHECK(!value.it_value.tv_sec && !value.it_value.tv_nsec);
    CHECK(!value.it_interval.tv_sec && !value.it_interval.tv_nsec);

    /* Once */
    int64_t start = now(CLOCK_MONOTONIC);
    CHECK(!set(fd, 0, 100, 0));
    CHECK(poll(&pfd, 1, 5000) == 1 && pfd.revents == POLLIN);
    CHECK(now(CLOCK_MONOTONIC) - start >= 99);
    CHECK(read(fd, &count, sizeof(count)) == 8 && count == 1);
    CHECK(FAILS(read(fd, &count, sizeof(count)), EAGAIN));

    /* Again and again, also when nobody reads it */
    CHECK(!fcntl(fd, F_SETFL, 0));
    CHECK(!set(fd, 0, 20, 30));
    usleep(150000);
    CHECK(read(fd, &count, sizeof(count)) == 8 && count >= 5);
    CHECK(read(fd, &count, sizeof(count)) == 8 && count >= 1);

    /* The state. The interval is returned as it was given. */
    value = (struct itimerspec){.it_value = {.tv_sec = 5000}, .it_interval = {.tv_sec = 10000000000, .tv_nsec = 7}};
    CHECK(!timerfd_settime(fd, 0, &value, &old));
    CHECK(old.it_interval.tv_sec == 0 && old.it_interval.tv_nsec == 30 * MS);
    CHECK(old.it_value.tv_sec == 0 && old.it_value.tv_nsec <= 30 * MS);
    value.it_interval.tv_sec = 1000;
    CHECK(!timerfd_settime(fd, 0, &value, NULL));
    CHECK(!timerfd_gettime(fd, &value));
    CHECK(value.it_value.tv_sec == 4999 || value.it_value.tv_sec == 5000);
    CHECK(value.it_interval.tv_sec == 1000 && value.it_interval.tv_nsec == 7);

    /* Never */
    value = (struct itimerspec){.it_value = {.tv_sec = INT64_MAX}};
    CHECK(!timerfd_settime(fd, 0, &value, NULL));
    CHECK(poll(&pfd, 1, 20) == 0);

    /* Absolute, in the future and in the past */
    start = now(CLOCK_MONOTONIC);
    CHECK(!set(fd, TFD_TIMER_ABSTIME, now(clock) + 200, 0));
    CHECK(read(fd, &count, sizeof(count)) == 8 && count == 1);
    CHECK(now(CLOCK_MONOTONIC) - start >= 198 && now(CLOCK_MONOTONIC) - start < 5000);
    CHECK(!set(fd, TFD_TIMER_ABSTIME, now(clock), 40));
    usleep(100000);
    CHECK(read(fd, &count, sizeof(count)) == 8 && count >= 3);

    /* Stop */
    CHECK(!set(fd, 0, 0, 0));
    CHECK(poll(&pfd, 1, 50) == 0);

    /* Errors */
    CHECK(FAILS(read(fd, &count, 7), EINVAL));
    CHECK(FAILS(write(fd, "x", 1), EINVAL));
    CHECK(FAILS(set(fd, 4, 1, 1), EINVAL));
    CHECK(FAILS(set(fd, 0, -1000, 0), EINVAL));
    value = (struct itimerspec){.it_value = {.tv_nsec = 1000000000}};
    CHECK(FAILS(timerfd_settime(fd, 0, &value, NULL), EINVAL));
    CHECK(!close(fd));
    CHECK(FAILS(timerfd_gettime(fd, &value), EBADF));
    CHECK(FAILS(set(fd, 0, 1, 1), EBADF));

    return 0;
}

#ifdef TEST_THREADS

/* timerfd_settime() gets the old time with fstat(), and then sets the new one with write(). With the linker option --wrap,
 * the library calls the functions here instead of fstat() and pthread_mutex_lock(). So the other thread always begins
 * exactly between the two steps. The first one goes on when the other one is finished, or waits for the lock. One of them
 * always happens, so this does not depend on the time. */
static int timer;
static pthread_t other;
static bool start_other;
static _Thread_local bool is_other;
static atomic_bool go_on;
static struct itimerspec other_old;

int __real_fstat(int fd, struct stat *st);
int __real_pthread_mutex_lock(pthread_mutex_t *mutex);

static void *set_other(void *arg)
{
    const struct itimerspec value = times(100000, 3000);

    is_other = true;
    const int ret = timerfd_settime(timer, 0, &value, &other_old);
    go_on = true;

    return ret ? arg : NULL;
}

int __wrap_pthread_mutex_lock(pthread_mutex_t *mutex)
{
    if (is_other)
    {
        go_on = true;
    }

    return __real_pthread_mutex_lock(mutex);
}

int __wrap_fstat(int fd, struct stat *st)
{
    const int ret = __real_fstat(fd, st);

    if (start_other)
    {
        start_other = false;

        /* The other thread can set go_on before pthread_create() returns */
        if (pthread_create(&other, NULL, set_other, &timer))
        {
            return -1;
        }

        while (!go_on)
        {
            usleep(1000);
        }
    }

    return ret;
}

static int test_two_threads(void)
{
    const struct itimerspec value = times(100000, 2000);
    struct itimerspec old;
    void *failed = &timer;

    timer = timerfd_create(CLOCK_MONOTONIC, 0);
    CHECK(timer >= 0 && !set(timer, 0, 100000, 1000));
    start_other = true;
    CHECK(!timerfd_settime(timer, 0, &value, &old));
    CHECK(!pthread_join(other, &failed) && !failed);

    /* Each one gets what it has replaced: 1 s, and then 2 s */
    CHECK(old.it_interval.tv_sec == 1);
    CHECK(other_old.it_interval.tv_sec == 2);
    CHECK(!timerfd_gettime(timer, &old) && old.it_interval.tv_sec == 3);
    CHECK(!close(timer));

    return 0;
}

#endif

int main(void)
{
    CHECK(!test_clock(CLOCK_MONOTONIC));
    CHECK(!test_clock(CLOCK_REALTIME));
    CHECK(FAILS(timerfd_create(CLOCK_MONOTONIC, 1), EINVAL));

#ifdef __wasi__
    CHECK(FAILS(timerfd_create(NULL, 0), EINVAL));
    int fd = timerfd_create(CLOCK_REALTIME, 0);
    CHECK(fd >= 0);
    CHECK(FAILS(set(fd, TFD_TIMER_CANCEL_ON_SET | TFD_TIMER_ABSTIME, 1, 1), EINVAL));
#endif

#ifdef TEST_THREADS
    CHECK(!test_two_threads());
    printf("timerfd works, with threads\n");
#else
    printf("timerfd works\n");
#endif

    return 0;
}
