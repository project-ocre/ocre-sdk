/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */

/* TCP sockets, on top of the driver net of Ocre. In its directory, open("tcp/HOST:PORT") is a new connection, and
 * open("tcp-listen/PORT") a new server.
 *
 * So there is no file for a socket that is not bound or connected yet. Until then, its descriptor is the directory. Later
 * the real file gets the same number. What the directory cannot remember is in a list, with one item for each socket that
 * needs it. A descriptor that is closed gets out of the list when the next one is added: close() is the one of the C
 * library, and Ocre does not use the number of a virtual file again.
 *
 * read(), write(), readv(), writev(), fcntl() and ioctl() replace the ones of the C library. For everything that is not a
 * socket, they do the same. */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <wasi/api.h>
#include <wasi/libc.h>

#include "socket_names.h"

/* A name has at most 253 characters */
#define PATH_SIZE 512

/* If the program does not choose the port, it is one of these, as in other systems */
#define FIRST_FREE_PORT 49152
#define FREE_PORTS (65536 - FIRST_FREE_PORT)

union address
{
    struct sockaddr any;
    struct sockaddr_in ip4;
    struct sockaddr_in6 ip6;
};

enum state
{
    UNUSED,     /* The descriptor is the directory */
    BOUND,      /* The descriptor is a server, but the program did not call listen() yet */
    LISTENING,  /* The same, after listen() */
    CONNECTING, /* The program does not know yet if it worked */
    CONNECTED,
    FAILED, /* The program knows that connect() has failed */
};

struct item
{
    struct item *next;
    int fd;
    enum state state;
    int family;
    bool bound;     /* Also if there is no port yet */
    bool managed;   /* The file never waits. Instead, the functions here do it, because they know for how long. */
    bool nonblock;  /* What the program wants. Only for UNUSED and with managed, or the file knows it. */
    uint16_t port;  /* Of a server. 0 if there is none yet */
    int receive_ms; /* 0 to wait forever */
    int send_ms;
    union address peer;
};

struct name
{
    struct name *next;
    uint32_t number;
    char text[];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* For everything here */
static struct item *items;
static struct name *names;
static char *directory; /* NULL before the first socket */

/* Most programs do not need this, so do not look for it each time. It never becomes false again. */
static volatile bool has_managed;

static int fail(int error)
{
    errno = error;

    return -1;
}

/* Close a file, and keep errno */
static void discard(int fd)
{
    const int error = errno;

    close(fd);
    errno = error;
}

/* The list. The functions with _locked need the lock. */

static bool is_open(int fd)
{
    __wasi_fdstat_t stat;

    return __wasi_fd_fdstat_get(fd, &stat) != __WASI_ERRNO_BADF;
}

static void remove_closed_locked(void)
{
    struct item **link = &items;

    while (*link)
    {
        struct item *item = *link;

        if (is_open(item->fd))
        {
            link = &item->next;
        }
        else
        {
            *link = item->next;
            free(item);
        }
    }
}

/* Returns NULL if there is none, or if the descriptor was closed */
static struct item *find_locked(int fd)
{
    struct item *item = items;

    while (item && item->fd != fd)
    {
        item = item->next;
    }

    return item && is_open(fd) ? item : NULL;
}

static struct item *add_locked(int fd, enum state state, int family)
{
    remove_closed_locked();

    struct item *item = calloc(1, sizeof(*item));

    if (item)
    {
        item->fd = fd;
        item->state = state;
        item->family = family;
        item->peer.any.sa_family = family;
        item->next = items;
        items = item;
    }

    return item;
}

/* Copy the item of a socket. Returns false if there is none. */
static bool get_item(int fd, struct item *copy)
{
    pthread_mutex_lock(&lock);

    const struct item *item = find_locked(fd);

    if (item)
    {
        *copy = *item;
    }

    pthread_mutex_unlock(&lock);

    return item;
}

static void set_state(int fd, enum state state)
{
    pthread_mutex_lock(&lock);

    struct item *item = find_locked(fd);

    if (item)
    {
        item->state = state;
    }

    pthread_mutex_unlock(&lock);
}

/* A socket without an item is a client of accept(), or a file that the program has opened itself. Returns -1 with errno
 * if it is not a socket. */
static int check_socket(int fd)
{
    __wasi_fdstat_t stat;
    const __wasi_errno_t error = __wasi_fd_fdstat_get(fd, &stat);

    if (error)
    {
        return fail(error);
    }

    return stat.fs_filetype == __WASI_FILETYPE_SOCKET_STREAM ? 0 : fail(ENOTSOCK);
}

/* The same as get_item(). If there is none, it describes a connection whose other side is not known. Returns -1 with errno
 * if it is not a socket. */
static int get_socket(int fd, struct item *copy)
{
    if (get_item(fd, copy))
    {
        return 0;
    }

    *copy = (struct item){.fd = fd, .state = CONNECTED, .family = AF_INET, .peer.any.sa_family = AF_INET};

    return check_socket(fd);
}

static bool is_file_nonblock(int fd)
{
    __wasi_fdstat_t stat;

    return !__wasi_fd_fdstat_get(fd, &stat) && (stat.fs_flags & __WASI_FDFLAGS_NONBLOCK);
}

static bool is_nonblock(const struct item *item)
{
    return item->state == UNUSED || item->managed ? item->nonblock : is_file_nonblock(item->fd);
}

/* The file does not wait anymore. Without this, a function could wait forever after poll(): another thread can have read
 * the data, or the client is gone before accept(). Returns NULL without memory. */
static struct item *manage_locked(int fd)
{
    struct item *item = find_locked(fd);

    if (!item)
    {
        item = add_locked(fd, CONNECTED, AF_INET);
    }

    if (item && !item->managed)
    {
        item->nonblock = is_nonblock(item);
        item->managed = true;
        has_managed = true;

        if (item->state != UNUSED && __wasi_fd_fdstat_set_flags(fd, __WASI_FDFLAGS_NONBLOCK))
        {
            item->managed = false;
            return NULL;
        }
    }

    return item;
}

/* After open(), which can take minutes. In the meantime, another thread can have set a timeout or O_NONBLOCK, and the item
 * was still UNUSED, so the file does not know it. opened_nonblock is how the file was opened. */
static void update_file_locked(struct item *item, bool opened_nonblock)
{
    const bool nonblock = item->nonblock || item->managed;

    if (nonblock != opened_nonblock && __wasi_fd_fdstat_set_flags(item->fd, nonblock ? __WASI_FDFLAGS_NONBLOCK : 0))
    {
        item->managed = false;
    }
}

static int64_t get_ms(void)
{
    struct timespec now = {0};

    clock_gettime(CLOCK_MONOTONIC, &now);

    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* Wait before a function is tried again, which has failed with EAGAIN. start is the time of the first try, and ms is 0 to
 * wait forever. Returns -1 with EAGAIN if this is too long. */
static int wait_again(int fd, short events, int64_t start, int ms)
{
    struct pollfd file = {.fd = fd, .events = events};
    const int64_t left = ms ? start + ms - get_ms() : -1;

    if (ms && left <= 0)
    {
        return fail(EAGAIN);
    }

    const int count = poll(&file, 1, (int)left);

    if (!count)
    {
        errno = EAGAIN;
    }

    return count > 0 ? 0 : -1;
}

/* Names */

/* These addresses are never used in a network: 240.0.0.0/4 is reserved, and what is sent to 100::/64 is discarded */
static void number_to_address(uint32_t number, struct sockaddr *address)
{
    if (address->sa_family == AF_INET)
    {
        ((struct sockaddr_in *)address)->sin_addr.s_addr = htonl(0xf0000000 + number);
        return;
    }

    struct in6_addr *ip6 = &((struct sockaddr_in6 *)address)->sin6_addr;

    number = htonl(number);
    memset(ip6, 0, sizeof(*ip6));
    ip6->s6_addr[0] = 1;
    memcpy(&ip6->s6_addr[12], &number, sizeof(number));
}

int ocre_socket_add_name(const char *text, struct sockaddr *address)
{
    int ret = 0;

    pthread_mutex_lock(&lock);

    struct name *name = names;

    while (name && strcmp(name->text, text))
    {
        name = name->next;
    }

    /* It is never freed, because the program can use the address again at any time */
    if (!name)
    {
        name = malloc(sizeof(*name) + strlen(text) + 1);

        if (name)
        {
            strcpy(name->text, text);
            name->number = names ? names->number + 1 : 1;
            name->next = names;
            names = name;
        }
    }

    if (name)
    {
        number_to_address(name->number, address);
    }
    else
    {
        ret = fail(ENOMEM);
    }

    pthread_mutex_unlock(&lock);

    return ret;
}

/* The name that the address stands for, or NULL */
static const char *find_name(const union address *address)
{
    const char *text = NULL;

    pthread_mutex_lock(&lock);

    for (const struct name *name = names; name && !text; name = name->next)
    {
        union address other = {.any.sa_family = address->any.sa_family};

        number_to_address(name->number, &other.any);

        if (address->any.sa_family == AF_INET
                ? address->ip4.sin_addr.s_addr == other.ip4.sin_addr.s_addr
                : !memcmp(&address->ip6.sin6_addr, &other.ip6.sin6_addr, sizeof(other.ip6.sin6_addr)))
        {
            text = name->text;
        }
    }

    pthread_mutex_unlock(&lock);

    return text;
}

/* Addresses */

static uint16_t get_port(const union address *address)
{
    return ntohs(address->any.sa_family == AF_INET ? address->ip4.sin_port : address->ip6.sin6_port);
}

static bool is_any(const union address *address)
{
    if (address->any.sa_family == AF_INET)
    {
        return address->ip4.sin_addr.s_addr == htonl(INADDR_ANY);
    }

    return IN6_IS_ADDR_UNSPECIFIED(&address->ip6.sin6_addr);
}

/* Read an address of the program, which has to be of the same family as the socket */
static int read_address(const struct item *item, const struct sockaddr *in, socklen_t size, union address *address)
{
    const socklen_t needed = item->family == AF_INET ? sizeof(address->ip4) : sizeof(address->ip6);

    if (!in)
    {
        return fail(EFAULT);
    }

    if (size < sizeof(in->sa_family))
    {
        return fail(EINVAL);
    }

    if (in->sa_family != item->family)
    {
        return fail(EAFNOSUPPORT);
    }

    if (size < needed)
    {
        return fail(EINVAL);
    }

    memset(address, 0, sizeof(*address));
    memcpy(address, in, needed);

    return 0;
}

static int write_address(const union address *address, struct sockaddr *out, socklen_t *size)
{
    const socklen_t needed = address->any.sa_family == AF_INET ? sizeof(address->ip4) : sizeof(address->ip6);

    if (!out || !size)
    {
        return fail(EFAULT);
    }

    memcpy(out, address, *size < needed ? *size : needed);
    *size = needed;

    return 0;
}

static int client_path(const union address *address, char *path)
{
    const char *name = find_name(address);
    const unsigned int port = get_port(address);
    char text[INET6_ADDRSTRLEN];
    char scope[12] = "";
    int size;

    if (!port)
    {
        return fail(EADDRNOTAVAIL);
    }

    if (name)
    {
        size = snprintf(path, PATH_SIZE, "%s/tcp/%s:%u", directory, name, port);
    }
    else if (address->any.sa_family == AF_INET)
    {
        inet_ntop(AF_INET, &address->ip4.sin_addr, text, sizeof(text));
        size = snprintf(path, PATH_SIZE, "%s/tcp/%s:%u", directory, text, port);
    }
    else if (IN6_IS_ADDR_V4MAPPED(&address->ip6.sin6_addr))
    {
        /* Not every system knows these */
        inet_ntop(AF_INET, &address->ip6.sin6_addr.s6_addr[12], text, sizeof(text));
        size = snprintf(path, PATH_SIZE, "%s/tcp/%s:%u", directory, text, port);
    }
    else
    {
        inet_ntop(AF_INET6, &address->ip6.sin6_addr, text, sizeof(text));

        if (address->ip6.sin6_scope_id)
        {
            snprintf(scope, sizeof(scope), "%%%u", (unsigned int)address->ip6.sin6_scope_id);
        }

        size = snprintf(path, PATH_SIZE, "%s/tcp/[%s%s]:%u", directory, text, scope, port);
    }

    return size < PATH_SIZE ? 0 : fail(ENAMETOOLONG);
}

/* Files */

static bool is_network(const char *path)
{
    char file[PATH_SIZE];
    struct stat st;

    if (snprintf(file, sizeof(file), "%s/tcp-listen/1", path) >= PATH_SIZE)
    {
        return false;
    }

    /* The options of the driver can forbid all servers, or this port. Only the driver answers so. */
    return stat(file, &st) ? errno == EACCES : S_ISSOCK(st.st_mode);
}

/* It is chosen only once, by the first socket */
static int find_directory(void)
{
    /* The second one is the one of "-k networking" */
    static const char *const paths[] = {"/dev/network", "/net"};
    const char *found = getenv("OCRE_NETWORK");
    int ret = 0;

    pthread_mutex_lock(&lock);

    if (directory)
    {
        goto finish;
    }

    if (found && *found)
    {
        found = is_network(found) ? found : NULL;
    }
    else
    {
        found = NULL;

        for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]) && !found; i++)
        {
            found = is_network(paths[i]) ? paths[i] : NULL;
        }
    }

    if (!found)
    {
        ret = fail(ENETDOWN);
        goto finish;
    }

    directory = strdup(found);
    ret = directory ? 0 : fail(ENOMEM);

finish:
    pthread_mutex_unlock(&lock);

    return ret;
}

/* Open a file of the driver, which gets the number of the socket */
static int open_as(int fd, const char *path, bool nonblock)
{
    const int file = open(path, O_RDWR | (nonblock ? O_NONBLOCK : 0));

    if (file < 0)
    {
        return -1;
    }

    if (__wasilibc_fd_renumber(file, fd))
    {
        discard(file);
        return -1;
    }

    return 0;
}

/* Look at a connection that was started without waiting. Returns 0 if it is established, EAGAIN if it is not known yet,
 * or the reason why it has failed. */
static int check_connecting(int fd)
{
    struct pollfd file = {.fd = fd, .events = POLLOUT};
    char byte;

    if (poll(&file, 1, 0) <= 0)
    {
        return EAGAIN;
    }

    /* This does nothing, but the error tells if there is a connection. A read would take data away. */
    if (__wasi_sock_shutdown(fd, 0) != __WASI_ERRNO_NOTCONN)
    {
        return 0;
    }

    return read(fd, &byte, 1) < 0 ? errno : 0;
}

/* The same, for a socket in the state CONNECTING, and store the new state */
static int finish_connecting(struct item *item)
{
    const int error = check_connecting(item->fd);

    if (error != EAGAIN)
    {
        item->state = error ? FAILED : CONNECTED;
        set_state(item->fd, item->state);
    }

    return error;
}

static int open_server(const struct item *item, uint16_t port)
{
    char path[PATH_SIZE];

    if (snprintf(path, sizeof(path), "%s/tcp-listen/%u", directory, port) >= PATH_SIZE)
    {
        return fail(ENAMETOOLONG);
    }

    if (open_as(item->fd, path, item->nonblock || item->managed))
    {
        return -1;
    }

    pthread_mutex_lock(&lock);

    struct item *current = find_locked(item->fd);

    if (current)
    {
        update_file_locked(current, item->nonblock || item->managed);
        current->state = BOUND;
        current->bound = true;
        current->port = port;
    }

    pthread_mutex_unlock(&lock);

    return 0;
}

/* The driver needs a number, so try them. Begin somewhere else each time, as other systems do. */
static int open_free_server(const struct item *item)
{
    struct timespec now = {0};

    clock_gettime(CLOCK_MONOTONIC, &now);

    for (unsigned int i = 0; i < FREE_PORTS; i++)
    {
        if (!open_server(item, FIRST_FREE_PORT + (now.tv_nsec / 1000 + i) % FREE_PORTS))
        {
            return 0;
        }

        if (errno != EADDRINUSE)
        {
            break;
        }
    }

    return -1;
}

/* Sockets */

int socket(int domain, int type, int protocol)
{
    const int flags = type & (SOCK_NONBLOCK | SOCK_CLOEXEC);

    if (domain != AF_INET && domain != AF_INET6)
    {
        return fail(EAFNOSUPPORT);
    }

    if ((type & ~flags) != SOCK_STREAM || (protocol && protocol != IPPROTO_TCP))
    {
        return fail(EPROTONOSUPPORT);
    }

    if (find_directory())
    {
        return -1;
    }

    const int fd = open(directory, O_RDONLY | O_DIRECTORY);
    if (fd < 0)
    {
        return -1;
    }

    pthread_mutex_lock(&lock);

    struct item *item = add_locked(fd, UNUSED, domain);

    if (item)
    {
        item->nonblock = flags & SOCK_NONBLOCK;
    }

    pthread_mutex_unlock(&lock);

    if (!item)
    {
        close(fd);
        return fail(ENOMEM);
    }

    return fd;
}

int bind(int fd, const struct sockaddr *in, socklen_t size)
{
    struct item item;
    union address address;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    if (item.state != UNUSED || item.bound)
    {
        return fail(EINVAL);
    }

    if (read_address(&item, in, size, &address))
    {
        return -1;
    }

    /* The driver listens on all the addresses. A program that wants only one of them must not be open for everybody. */
    if (!is_any(&address))
    {
        return fail(EADDRNOTAVAIL);
    }

    /* Here and not in listen(), because this is where a program expects EADDRINUSE */
    if (get_port(&address))
    {
        return open_server(&item, get_port(&address));
    }

    pthread_mutex_lock(&lock);

    struct item *current = find_locked(fd);

    if (current)
    {
        current->bound = true;
    }

    pthread_mutex_unlock(&lock);

    return 0;
}

int listen(int fd, int backlog)
{
    struct item item;

    (void)backlog;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    if (item.state == UNUSED && open_free_server(&item))
    {
        return -1;
    }

    if (item.state != UNUSED && item.state != BOUND && item.state != LISTENING)
    {
        return fail(EINVAL);
    }

    set_state(fd, LISTENING);

    return 0;
}

int connect(int fd, const struct sockaddr *in, socklen_t size)
{
    struct item item;
    union address address;
    char path[PATH_SIZE];
    int error;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    switch (item.state)
    {
    case BOUND:
        /* The driver cannot choose the port of this side */
        return fail(EOPNOTSUPP);
    case LISTENING:
    case CONNECTED:
        return fail(EISCONN);
    case CONNECTING:
        error = finish_connecting(&item);
        return error ? fail(error == EAGAIN ? EALREADY : error) : 0;
    default:
        break;
    }

    if (read_address(&item, in, size, &address) || client_path(&address, path))
    {
        return -1;
    }

    const bool nonblock = is_nonblock(&item);

    if (open_as(fd, path, nonblock || item.managed))
    {
        return -1;
    }

    pthread_mutex_lock(&lock);

    struct item *current = find_locked(fd);

    if (current)
    {
        update_file_locked(current, nonblock || item.managed);
        current->state = nonblock || item.managed ? CONNECTING : CONNECTED;
        current->peer = address;
    }

    pthread_mutex_unlock(&lock);

    if (nonblock)
    {
        /* Also if it is already known, because this is what programs expect */
        return fail(EINPROGRESS);
    }

    if (!item.managed)
    {
        return 0;
    }

    const int64_t start = get_ms();

    while ((error = finish_connecting(&item)) == EAGAIN)
    {
        if (wait_again(fd, POLLOUT, start, item.send_ms))
        {
            return fail(errno == EAGAIN ? EINPROGRESS : errno);
        }
    }

    return error ? fail(error) : 0;
}

int accept4(int fd, struct sockaddr *restrict out, socklen_t *restrict size, int flags)
{
    struct item item;
    __wasi_fd_t client;

    if (flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC))
    {
        return fail(EINVAL);
    }

    if (get_socket(fd, &item))
    {
        return -1;
    }

    /* For the others, the driver knows it: the program can also have opened a server itself */
    if (item.state == UNUSED || item.state == BOUND)
    {
        return fail(EINVAL);
    }

    const int64_t start = item.receive_ms ? get_ms() : 0;
    __wasi_errno_t error;

    while ((error = __wasi_sock_accept(fd, flags & SOCK_NONBLOCK ? __WASI_FDFLAGS_NONBLOCK : 0, &client)))
    {
        if (error != __WASI_ERRNO_AGAIN || !item.managed || item.nonblock)
        {
            return fail(error);
        }

        if (wait_again(fd, POLLIN, start, item.receive_ms))
        {
            return -1;
        }
    }

    /* The driver does not tell the address, so it is 0.0.0.0 with the port 0. This is also what getpeername() says later.
     * Without memory, it only says it in the wrong family. */
    if (item.family == AF_INET6)
    {
        pthread_mutex_lock(&lock);
        add_locked(client, CONNECTED, AF_INET6);
        pthread_mutex_unlock(&lock);
    }

    if (out && size)
    {
        write_address(&(union address){.any.sa_family = item.family}, out, size);
    }

    return client;
}

int accept(int fd, struct sockaddr *restrict out, socklen_t *restrict size)
{
    return accept4(fd, out, size, 0);
}

int shutdown(int fd, int how)
{
    struct item item;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    if (!how || (how & ~SHUT_RDWR))
    {
        return fail(EINVAL);
    }

    const __wasi_errno_t error = item.state == UNUSED ? __WASI_ERRNO_NOTCONN : __wasi_sock_shutdown(fd, how);

    return error ? fail(error) : 0;
}

int getsockname(int fd, struct sockaddr *restrict out, socklen_t *restrict size)
{
    struct item item;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    /* The program asked for any port, and now it wants to know which one it is */
    if (item.state == UNUSED && item.bound && (open_free_server(&item) || !get_item(fd, &item)))
    {
        return -1;
    }

    union address address = {.any.sa_family = item.family};

    if (item.family == AF_INET)
    {
        address.ip4.sin_port = htons(item.port);
    }
    else
    {
        address.ip6.sin6_port = htons(item.port);
    }

    return write_address(&address, out, size);
}

int getpeername(int fd, struct sockaddr *restrict out, socklen_t *restrict size)
{
    struct item item;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    /* Many programs do this to know if connect() has worked. If not, the state does not change, because SO_ERROR still has
     * to tell the reason. */
    if (item.state == CONNECTING && !check_connecting(fd))
    {
        item.state = CONNECTED;
        set_state(fd, CONNECTED);
    }

    if (item.state != CONNECTED)
    {
        return fail(ENOTCONN);
    }

    return write_address(&item.peer, out, size);
}

/* Options */

static int set_timeout(int fd, int option, const void *value, socklen_t size)
{
    const struct timeval *time = value;
    int64_t ms;

    if (size < sizeof(*time))
    {
        return fail(EINVAL);
    }

    if (time->tv_usec < 0 || time->tv_usec >= 1000000)
    {
        return fail(EDOM);
    }

    /* A short time must not become 0, which is forever */
    ms = time->tv_sec < 0 || time->tv_sec > INT_MAX / 1000 - 1 ? 0 : (int64_t)time->tv_sec * 1000;
    ms += time->tv_sec < 0 ? 0 : (time->tv_usec + 999) / 1000;

    pthread_mutex_lock(&lock);

    struct item *item = manage_locked(fd);

    if (item)
    {
        *(option == SO_RCVTIMEO ? &item->receive_ms : &item->send_ms) = (int)ms;
    }

    pthread_mutex_unlock(&lock);

    return item ? 0 : fail(ENOMEM);
}

int setsockopt(int fd, int level, int option, const void *value, socklen_t size)
{
    struct item item;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    if (!value)
    {
        return fail(EFAULT);
    }

    if (level == SOL_SOCKET && (option == SO_RCVTIMEO || option == SO_SNDTIMEO))
    {
        return set_timeout(fd, option, value, size);
    }

    /* All the others begin with an int, also struct linger */
    if (size < sizeof(int))
    {
        return fail(EINVAL);
    }

    const bool on = *(const int *)value;

    if (level == SOL_SOCKET)
    {
        switch (option)
        {
        case SO_REUSEADDR: /* The driver always enables these two */
        case SO_KEEPALIVE:
        case SO_BROADCAST: /* For TCP, it has no effect on other systems either */
        case SO_SNDBUF:    /* The size is only a wish */
        case SO_RCVBUF:
            return 0;
        case SO_REUSEPORT:
        case SO_LINGER:
            return on ? fail(ENOPROTOOPT) : 0;
        default:
            break;
        }
    }

    /* Without this one, a small write can only arrive later */
    if (level == IPPROTO_TCP && option == TCP_NODELAY)
    {
        return 0;
    }

    /* A server always gets the clients of IPv4 too */
    if (level == IPPROTO_IPV6 && option == IPV6_V6ONLY && !on)
    {
        return 0;
    }

    return fail(ENOPROTOOPT);
}

static int write_option(const void *value, socklen_t value_size, void *out, socklen_t *size)
{
    if (!out || !size)
    {
        return fail(EFAULT);
    }

    *size = *size < value_size ? *size : value_size;
    memcpy(out, value, *size);

    return 0;
}

int getsockopt(int fd, int level, int option, void *restrict out, socklen_t *restrict size)
{
    struct item item;
    int value = 0;

    if (get_socket(fd, &item))
    {
        return -1;
    }

    if (level == SOL_SOCKET)
    {
        switch (option)
        {
        case SO_TYPE:
            value = SOCK_STREAM;
            break;
        case SO_ERROR:
            value = item.state == CONNECTING ? finish_connecting(&item) : 0;
            value = value == EAGAIN ? 0 : value;
            break;
        case SO_DOMAIN:
            value = item.family;
            break;
        case SO_PROTOCOL:
            value = IPPROTO_TCP;
            break;
        case SO_ACCEPTCONN:
            value = item.state == LISTENING;
            break;
        case SO_REUSEADDR:
        case SO_KEEPALIVE:
            value = 1;
            break;
        case SO_REUSEPORT:
        case SO_BROADCAST:
            break;
        case SO_LINGER:
            return write_option(&(struct linger){0}, sizeof(struct linger), out, size);
        case SO_RCVTIMEO:
        case SO_SNDTIMEO:
        {
            const int ms = option == SO_RCVTIMEO ? item.receive_ms : item.send_ms;
            const struct timeval time = {.tv_sec = ms / 1000, .tv_usec = ms % 1000 * 1000};

            return write_option(&time, sizeof(time), out, size);
        }
        default:
            return fail(ENOPROTOOPT);
        }
    }
    else if (!(level == IPPROTO_TCP && option == TCP_NODELAY) && !(level == IPPROTO_IPV6 && option == IPV6_V6ONLY))
    {
        return fail(ENOPROTOOPT);
    }

    return write_option(&value, sizeof(value), out, size);
}

/* Data */

/* A descriptor that is still the directory gives other errors */
static ssize_t fail_transfer(int fd, __wasi_errno_t error)
{
    struct item item;

    if ((error == __WASI_ERRNO_BADF || error == __WASI_ERRNO_ISDIR || error == __WASI_ERRNO_NOTSOCK) &&
        get_item(fd, &item) && item.state == UNUSED)
    {
        return fail(ENOTCONN);
    }

    /* As in the C library */
    return fail(error == __WASI_ERRNO_NOTCAPABLE ? EBADF : error);
}

/* Only the functions for sockets fail with ENOTSOCK */
static __wasi_errno_t transfer_once(int fd, const struct iovec *parts, int count, bool writing, bool socket, size_t *done)
{
    __wasi_roflags_t flags;

    if (writing)
    {
        const __wasi_ciovec_t *data = (const __wasi_ciovec_t *)parts;

        return socket ? __wasi_sock_send(fd, data, count, 0, done) : __wasi_fd_write(fd, data, count, done);
    }

    const __wasi_iovec_t *data = (const __wasi_iovec_t *)parts;

    return socket ? __wasi_sock_recv(fd, data, count, 0, done, &flags) : __wasi_fd_read(fd, data, count, done);
}

/* The same, and wait here if the file does not do it */
static __wasi_errno_t transfer(int fd, const struct iovec *parts, int count, bool writing, bool socket, int flags,
                               size_t *done)
{
    struct item item;

    if (flags & MSG_DONTWAIT)
    {
        pthread_mutex_lock(&lock);

        const bool ok = check_socket(fd) || manage_locked(fd);

        pthread_mutex_unlock(&lock);

        if (!ok)
        {
            return __WASI_ERRNO_NOMEM;
        }
    }

    if (!has_managed || !get_item(fd, &item) || !item.managed || item.state == UNUSED)
    {
        return transfer_once(fd, parts, count, writing, socket, done);
    }

    const int ms = writing ? item.send_ms : item.receive_ms;
    const int64_t start = ms ? get_ms() : 0;
    __wasi_errno_t error;

    while ((error = transfer_once(fd, parts, count, writing, socket, done)) == __WASI_ERRNO_AGAIN)
    {
        if (item.nonblock || (flags & MSG_DONTWAIT))
        {
            break;
        }

        if (wait_again(fd, writing ? POLLOUT : POLLIN, start, ms))
        {
            return errno;
        }
    }

    return error;
}

static bool is_blocking_socket(int fd)
{
    struct item item;

    return !check_socket(fd) && (get_item(fd, &item) ? !is_nonblock(&item) : !is_file_nonblock(fd));
}

/* If all is true, it continues until everything is done. A file does only a part of it if it cannot do more now. */
static ssize_t transfer_parts(int fd, const struct iovec *parts, int count, bool writing, bool socket, bool all, int flags)
{
    size_t size = 0;
    size_t total = 0;
    size_t skip = 0; /* What is done of the first part */
    size_t done = 0;

    if (count < 0 || count > IOV_MAX)
    {
        return fail(EINVAL);
    }

    for (int i = 0; i < count; i++)
    {
        size += parts[i].iov_len;
    }

    const __wasi_errno_t error = transfer(fd, parts, count, writing, socket, flags, &done);

    if (error)
    {
        return fail_transfer(fd, error);
    }

    total = skip = done;

    if (!all || (flags & MSG_DONTWAIT) || !done || total == size || !is_blocking_socket(fd))
    {
        return total;
    }

    while (done && total < size)
    {
        for (; skip >= parts->iov_len; parts++)
        {
            skip -= parts->iov_len;
        }

        const struct iovec rest = {.iov_base = (char *)parts->iov_base + skip, .iov_len = parts->iov_len - skip};

        /* The next call tells the error */
        if (transfer(fd, &rest, 1, writing, socket, flags, &done))
        {
            break;
        }

        total += done;
        skip += done;
    }

    return total;
}

static ssize_t send_parts(int fd, const struct iovec *parts, int count, int flags)
{
    if (flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL))
    {
        return fail(EOPNOTSUPP);
    }

    return transfer_parts(fd, parts, count, true, true, true, flags);
}

static ssize_t receive_parts(int fd, const struct iovec *parts, int count, int flags)
{
    if (flags & ~(MSG_DONTWAIT | MSG_NOSIGNAL | MSG_WAITALL))
    {
        return fail(EOPNOTSUPP);
    }

    return transfer_parts(fd, parts, count, false, true, flags & MSG_WAITALL, flags);
}

ssize_t send(int fd, const void *data, size_t size, int flags)
{
    return send_parts(fd, &(struct iovec){.iov_base = (void *)data, .iov_len = size}, 1, flags);
}

ssize_t recv(int fd, void *data, size_t size, int flags)
{
    return receive_parts(fd, &(struct iovec){.iov_base = data, .iov_len = size}, 1, flags);
}

/* With TCP, the address has no effect */
ssize_t sendto(int fd, const void *data, size_t size, int flags, const struct sockaddr *address, socklen_t address_size)
{
    (void)address;
    (void)address_size;

    return send(fd, data, size, flags);
}

/* As in Linux, there is no address with TCP */
ssize_t recvfrom(int fd, void *restrict data, size_t size, int flags, struct sockaddr *restrict address,
                 socklen_t *restrict address_size)
{
    const ssize_t ret = recv(fd, data, size, flags);

    if (ret >= 0 && address && address_size)
    {
        *address_size = 0;
    }

    return ret;
}

ssize_t sendmsg(int fd, const struct msghdr *message, int flags)
{
    if (message->msg_controllen)
    {
        return fail(EOPNOTSUPP);
    }

    return send_parts(fd, message->msg_iov, message->msg_iovlen, flags);
}

ssize_t recvmsg(int fd, struct msghdr *message, int flags)
{
    const ssize_t ret = receive_parts(fd, message->msg_iov, message->msg_iovlen, flags);

    if (ret >= 0)
    {
        message->msg_namelen = 0;
        message->msg_controllen = 0;
        message->msg_flags = 0;
    }

    return ret;
}

/* The functions of the C library. A write to a socket that waits does everything, as in other systems, and the timeouts
 * are also for these functions. */

ssize_t read(int fd, void *data, size_t size)
{
    return transfer_parts(fd, &(struct iovec){.iov_base = data, .iov_len = size}, 1, false, false, false, 0);
}

ssize_t readv(int fd, const struct iovec *parts, int count)
{
    return transfer_parts(fd, parts, count, false, false, false, 0);
}

ssize_t write(int fd, const void *data, size_t size)
{
    return transfer_parts(fd, &(struct iovec){.iov_base = (void *)data, .iov_len = size}, 1, true, false, true, 0);
}

ssize_t writev(int fd, const struct iovec *parts, int count)
{
    return transfer_parts(fd, parts, count, true, false, true, 0);
}

/* If the file does not keep O_NONBLOCK for the program. Returns false if it does. */
static bool set_item_nonblock(int fd, bool nonblock)
{
    pthread_mutex_lock(&lock);

    struct item *item = find_locked(fd);
    const bool found = item && (item->state == UNUSED || item->managed);

    /* Also for the others, because connect() needs it again after a failure */
    if (item)
    {
        item->nonblock = nonblock;
    }

    pthread_mutex_unlock(&lock);

    return found;
}

static int get_flags(int fd)
{
    struct item item;
    __wasi_fdstat_t stat;

    if (get_item(fd, &item) && (item.state == UNUSED || item.managed))
    {
        return O_RDWR | (item.nonblock ? O_NONBLOCK : 0);
    }

    const __wasi_errno_t error = __wasi_fd_fdstat_get(fd, &stat);

    if (error)
    {
        return fail(error);
    }

    const bool readable = stat.fs_rights_base & (__WASI_RIGHTS_FD_READ | __WASI_RIGHTS_FD_READDIR);
    const bool writable = stat.fs_rights_base & __WASI_RIGHTS_FD_WRITE;

    if (!readable && !writable)
    {
        return stat.fs_flags | O_SEARCH;
    }

    return stat.fs_flags | (readable ? O_RDONLY : 0) | (writable ? O_WRONLY : 0);
}

static int set_flags(int fd, int flags)
{
    if (set_item_nonblock(fd, flags & O_NONBLOCK))
    {
        return 0;
    }

    const __wasi_errno_t error = __wasi_fd_fdstat_set_flags(fd, flags & 0xfff);

    return error ? fail(error) : 0;
}

int fcntl(int fd, int command, ...)
{
    va_list args;
    int flags = 0;

    switch (command)
    {
    case F_GETFD:
        /* As in the C library: no other program gets the descriptors */
        return FD_CLOEXEC;
    case F_SETFD:
        return 0;
    case F_GETFL:
        return get_flags(fd);
    case F_SETFL:
        va_start(args, command);
        flags = va_arg(args, int);
        va_end(args);
        return set_flags(fd, flags);
    default:
        return fail(EINVAL);
    }
}

static int count_readable(int fd, int *count)
{
    const __wasi_subscription_t files[] = {
        {.u = {.tag = __WASI_EVENTTYPE_FD_READ, .u.fd_read.file_descriptor = fd}},
        {.u = {.tag = __WASI_EVENTTYPE_CLOCK, .u.clock.id = __WASI_CLOCKID_MONOTONIC}},
    };
    __wasi_event_t events[2];
    size_t size;
    __wasi_errno_t error = __wasi_poll_oneoff(files, events, 2, &size);

    *count = 0;

    for (size_t i = 0; !error && i < size; i++)
    {
        if (events[i].type == __WASI_EVENTTYPE_FD_READ)
        {
            error = events[i].error;
            *count = error ? 0 : (int)events[i].fd_readwrite.nbytes;
        }
    }

    return error ? fail(error) : 0;
}

int ioctl(int fd, int request, ...)
{
    va_list args;

    va_start(args, request);
    int *value = va_arg(args, int *);
    va_end(args);

    if (request == FIONREAD)
    {
        return count_readable(fd, value);
    }

    if (request != FIONBIO)
    {
        return fail(EINVAL);
    }

    const int flags = get_flags(fd);

    return flags < 0 ? -1 : set_flags(fd, *value ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}
