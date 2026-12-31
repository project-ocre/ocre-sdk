/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */

/* On top of the driver timerfd of Ocre. The format is in docs/using/vfs/drivers/timerfd.md of ocre-runtime. */

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>

#define NS_PER_S 1000000000

/* The driver cannot return the old time and set the new one in one step. Without this, two threads could get the same old
 * time. */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* What is written to set the timer */
struct setting
{
    uint32_t absolute;
    uint32_t zero;
    int64_t first;
    int64_t interval;
    int64_t realtime; /* What the clocks show now */
    int64_t monotonic;
};

_Static_assert(sizeof(struct setting) == 40, "The size is a part of the format");

static bool is_valid(const struct timespec *time)
{
    return time->tv_sec >= 0 && time->tv_nsec >= 0 && time->tv_nsec < NS_PER_S;
}

/* If it is too long, it is the longest one, as in Linux */
static int64_t to_ns(const struct timespec *time)
{
    if (time->tv_sec >= INT64_MAX / NS_PER_S)
    {
        return INT64_MAX;
    }

    return (int64_t)time->tv_sec * NS_PER_S + time->tv_nsec;
}

static struct timespec from_ns(int64_t ns)
{
    return (struct timespec){.tv_sec = ns / NS_PER_S, .tv_nsec = ns % NS_PER_S};
}

static int64_t now(clockid_t clock)
{
    struct timespec time = {0};

    clock_gettime(clock, &time);

    return to_ns(&time);
}

int timerfd_create(clockid_t clockid, int flags)
{
    if ((clockid != CLOCK_REALTIME && clockid != CLOCK_MONOTONIC) || (flags & ~(TFD_NONBLOCK | TFD_CLOEXEC)))
    {
        errno = EINVAL;
        return -1;
    }

    int fd = open("/dev/timerfd", O_RDWR | (flags & TFD_NONBLOCK ? O_NONBLOCK : 0));
    if (fd < 0)
    {
        /* The errors of Linux are never about a path */
        if (errno == ENOENT || errno == ENOTCAPABLE)
        {
            errno = ENODEV;
        }
        return -1;
    }

    /* Without this, it is the other one */
    const uint32_t realtime = 0;
    if (clockid == CLOCK_REALTIME && write(fd, &realtime, sizeof(realtime)) < 0)
    {
        const int error = errno;
        close(fd);
        errno = error;
        return -1;
    }

    return fd;
}

int timerfd_gettime(int fd, struct itimerspec *curr_value)
{
    struct stat st;

    if (!curr_value)
    {
        errno = EFAULT;
        return -1;
    }

    if (fstat(fd, &st))
    {
        return -1;
    }

    if (!S_ISCHR(st.st_mode))
    {
        errno = EINVAL;
        return -1;
    }

    /* The driver uses these fields for this */
    curr_value->it_value = st.st_mtim;
    curr_value->it_interval = from_ns(st.st_size);

    return 0;
}

static int set_time_locked(int fd, int flags, const struct itimerspec *new_value, struct itimerspec *old_value)
{
    struct itimerspec old;

    if (!new_value)
    {
        errno = EFAULT;
        return -1;
    }

    if ((flags & ~TFD_TIMER_ABSTIME) || !is_valid(&new_value->it_value) || !is_valid(&new_value->it_interval))
    {
        errno = EINVAL;
        return -1;
    }

    /* Also if nobody asks for it, because this checks that it is not another file */
    if (timerfd_gettime(fd, &old))
    {
        return -1;
    }

    struct setting setting = {
        .absolute = flags,
        .first = to_ns(&new_value->it_value),
        .interval = to_ns(&new_value->it_interval),
    };

    if (flags)
    {
        setting.realtime = now(CLOCK_REALTIME);
        setting.monotonic = now(CLOCK_MONOTONIC);
    }

    if (write(fd, &setting, sizeof(setting)) < 0)
    {
        return -1;
    }

    if (old_value)
    {
        *old_value = old;
    }

    return 0;
}

int timerfd_settime(int fd, int flags, const struct itimerspec *new_value, struct itimerspec *old_value)
{
    pthread_mutex_lock(&lock);
    const int ret = set_time_locked(fd, flags, new_value, old_value);
    pthread_mutex_unlock(&lock);

    return ret;
}
