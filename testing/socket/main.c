/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/* Test of the TCP sockets. Except for the parts for WASI, it also passes on Linux without Ocre, which shows that the
 * functions work as there. It needs "-D /dev/network=net", or "-k networking". The exit code is 0 if everything works.
 *
 * It is the client and the server at the same time, so it needs nobody else. The system establishes a connection before
 * accept(), so this also works without threads. If there is an argument, it is a name of this device, to be looked up. */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#ifdef __wasi__
#include <wasi/api.h>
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

/* If a test does not end, its name is the last one */
#define RUN(test)             \
    do                        \
    {                         \
        printf("%s\n", #test); \
        fflush(stdout);       \
        CHECK(!(test));       \
    } while (0)

/* All of them in main() would need too much of the stack that the runtime engine has for the variables of WebAssembly */
#define TEST static __attribute__((noinline)) int

#define FAILS(call, error) (errno = 0, (call) == -1 && errno == (error))

#define LONG_TIME 10000 /* Milliseconds. Only for what has to happen, so the test does not wait for it */

#ifdef __wasi__
#define WASI(condition) CHECK(condition)
#else
#include <signal.h>
#include <sys/resource.h>
#define WASI(condition)
#endif

static struct sockaddr_in ip4(uint32_t address, uint16_t port)
{
    struct sockaddr_in result = {.sin_family = AF_INET, .sin_port = htons(port)};

    result.sin_addr.s_addr = htonl(address);

    return result;
}

#define ADDRESS(address, port) ((struct sockaddr *)&(struct sockaddr_in[]){ip4(address, port)}), sizeof(struct sockaddr_in)
#define LOCAL(port) ADDRESS(INADDR_LOOPBACK, port)

static uint16_t port_of(int fd)
{
    struct sockaddr_in address;
    socklen_t size = sizeof(address);

    return getsockname(fd, (struct sockaddr *)&address, &size) ? 0 : ntohs(address.sin_port);
}

/* A server on a free port */
static int start_server(uint16_t *port)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0 || bind(fd, ADDRESS(INADDR_ANY, 0)) || listen(fd, 2))
    {
        return -1;
    }

    *port = port_of(fd);

    return *port ? fd : -1;
}

/* Nobody listens on this port */
static uint16_t closed_port(void)
{
    uint16_t port = 0;

    close(start_server(&port));

    return port;
}

static int wait_for(int fd, short events)
{
    struct pollfd file = {.fd = fd, .events = events};

    return poll(&file, 1, LONG_TIME) > 0 ? file.revents : 0;
}

static bool is_ready(int fd, short events)
{
    struct pollfd file = {.fd = fd, .events = events};

    return poll(&file, 1, 0) > 0;
}

static int get_int(int fd, int level, int option)
{
    int value = -1;
    socklen_t size = sizeof(value);

    return getsockopt(fd, level, option, &value, &size) || size != sizeof(value) ? -1 : value;
}

static int set_int(int fd, int level, int option, int value)
{
    return setsockopt(fd, level, option, &value, sizeof(value));
}

static int64_t now(void)
{
    struct timespec time;

    clock_gettime(CLOCK_MONOTONIC, &time);

    return (int64_t)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

/* A connection. pair[0] is the client, and pair[1] is what accept() returns. */
static int connect_pair(int pair[2])
{
    uint16_t port;
    const int server = start_server(&port);

    CHECK(server >= 0);
    pair[0] = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(pair[0] >= 0);
    CHECK(!connect(pair[0], LOCAL(port)));
    pair[1] = accept(server, NULL, NULL);
    CHECK(pair[1] >= 0);
    CHECK(!close(server));

    return 0;
}

static void close_pair(const int pair[2])
{
    close(pair[0]);
    close(pair[1]);
}

#define MAX_SOCKETS 2048

/* As many sockets as there can be. If a function forgets to close a file, there are fewer. */
static int count_sockets(void)
{
    static int fds[MAX_SOCKETS];
    int count = 0;

    while (count < MAX_SOCKETS && (fds[count] = socket(AF_INET, SOCK_STREAM, 0)) >= 0)
    {
        count++;
    }

    const int error = errno;

    for (int i = 0; i < count; i++)
    {
        close(fds[i]);
    }

    errno = error;

    return count;
}

TEST test_errors(void)
{
    char byte = 0;
    struct sockaddr_in address = ip4(INADDR_LOOPBACK, 80);
    socklen_t size = sizeof(address);
    struct sockaddr *any = (struct sockaddr *)&address;

    CHECK(FAILS(socket(77, SOCK_STREAM, 0), EAFNOSUPPORT));
    CHECK(FAILS(socket(AF_INET, SOCK_STREAM, IPPROTO_UDP), EPROTONOSUPPORT));
    WASI(FAILS(socket(AF_INET, SOCK_DGRAM, 0), EPROTONOSUPPORT));
    WASI(FAILS(socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP), EPROTONOSUPPORT));

    /* A socket that is not connected */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(fd >= 0);
    CHECK(FAILS(recv(fd, &byte, 1, 0), ENOTCONN));
    CHECK(FAILS(read(fd, &byte, 1), ENOTCONN));
    WASI(FAILS(send(fd, &byte, 1, MSG_NOSIGNAL), ENOTCONN));
    WASI(FAILS(write(fd, &byte, 1), ENOTCONN));
    CHECK(FAILS(shutdown(fd, SHUT_RDWR), ENOTCONN));
    CHECK(FAILS(getpeername(fd, any, &size), ENOTCONN));
    CHECK(FAILS(accept(fd, NULL, NULL), EINVAL));
    CHECK(!getsockname(fd, any, &size) && size == sizeof(address));
    CHECK(address.sin_family == AF_INET && !address.sin_port && !address.sin_addr.s_addr);
    CHECK(get_int(fd, SOL_SOCKET, SO_ERROR) == 0);
    CHECK(get_int(fd, SOL_SOCKET, SO_TYPE) == SOCK_STREAM);
    CHECK(get_int(fd, SOL_SOCKET, SO_ACCEPTCONN) == 0);

    /* Wrong addresses. The socket can still be used after this. */
    address = ip4(INADDR_LOOPBACK, 80);
    CHECK(FAILS(connect(fd, any, 4), EINVAL));
    address.sin_family = 77;
    CHECK(FAILS(connect(fd, any, size), EAFNOSUPPORT));
    CHECK(FAILS(bind(fd, any, size), EAFNOSUPPORT));
    WASI(FAILS(connect(fd, LOCAL(0)), EADDRNOTAVAIL));
    WASI(FAILS(bind(fd, LOCAL(0)), EADDRNOTAVAIL));
    CHECK(FAILS(bind(fd, ADDRESS(0xc0000201, 0)), EADDRNOTAVAIL));
    const uint16_t port = closed_port();
    CHECK(!bind(fd, ADDRESS(INADDR_ANY, port)));
    CHECK(port_of(fd) == port);
    CHECK(FAILS(bind(fd, ADDRESS(INADDR_ANY, 0)), EINVAL));
    CHECK(FAILS(accept(fd, NULL, NULL), EINVAL));
    WASI(FAILS(connect(fd, LOCAL(1)), EOPNOTSUPP));
    CHECK(!listen(fd, 1) && !listen(fd, 1));
    CHECK(get_int(fd, SOL_SOCKET, SO_ACCEPTCONN) == 1);
    CHECK(FAILS(connect(fd, LOCAL(port)), EISCONN));
    CHECK(FAILS(recv(fd, &byte, 1, 0), ENOTCONN));
    CHECK(FAILS(accept4(fd, NULL, NULL, 1), EINVAL));

    /* A second server on the same port */
    const int second = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!set_int(second, SOL_SOCKET, SO_REUSEADDR, 1));
    CHECK(FAILS(bind(second, ADDRESS(INADDR_ANY, port)), EADDRINUSE));
    CHECK(!close(second) && !close(fd));

    /* A descriptor that is closed */
    CHECK(FAILS(connect(fd, LOCAL(80)), EBADF));
    CHECK(FAILS(bind(fd, LOCAL(80)), EBADF));
    CHECK(FAILS(listen(fd, 1), EBADF));
    CHECK(FAILS(accept(fd, NULL, NULL), EBADF));
    CHECK(FAILS(send(fd, &byte, 1, 0), EBADF));
    CHECK(FAILS(recv(fd, &byte, 1, 0), EBADF));
    CHECK(FAILS(read(fd, &byte, 1), EBADF));
    CHECK(FAILS(write(fd, &byte, 1), EBADF));
    CHECK(FAILS(shutdown(fd, SHUT_RDWR), EBADF));
    CHECK(FAILS(getsockname(fd, any, &size), EBADF));
    CHECK(FAILS(set_int(fd, SOL_SOCKET, SO_REUSEADDR, 1), EBADF));
    CHECK(FAILS(fcntl(fd, F_GETFL), EBADF));
    CHECK(FAILS(fcntl(fd, F_SETFL, O_NONBLOCK), EBADF));

    /* Something else */
    fd = open("/", O_RDONLY | O_DIRECTORY);
    CHECK(fd >= 0);
    CHECK(FAILS(connect(fd, LOCAL(80)), ENOTSOCK));
    CHECK(FAILS(listen(fd, 1), ENOTSOCK));
    CHECK(FAILS(accept(fd, NULL, NULL), ENOTSOCK));
    CHECK(FAILS(send(fd, &byte, 1, 0), ENOTSOCK));
    CHECK(FAILS(recv(fd, &byte, 1, 0), ENOTSOCK));
    CHECK(FAILS(read(fd, &byte, 1), EISDIR));
    CHECK(FAILS(get_int(fd, SOL_SOCKET, SO_ERROR), ENOTSOCK));
    CHECK(!close(fd));

    return 0;
}

TEST test_options(void)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct timeval time = {.tv_sec = 2, .tv_usec = 500000};
    socklen_t size = sizeof(time);

    CHECK(!set_int(fd, SOL_SOCKET, SO_REUSEADDR, 1));
    CHECK(get_int(fd, SOL_SOCKET, SO_REUSEADDR) == 1);
    CHECK(!set_int(fd, SOL_SOCKET, SO_KEEPALIVE, 1));
    CHECK(get_int(fd, SOL_SOCKET, SO_KEEPALIVE) == 1);
    CHECK(!set_int(fd, SOL_SOCKET, SO_RCVBUF, 65536));
    CHECK(!set_int(fd, IPPROTO_TCP, TCP_NODELAY, 1));
    CHECK(get_int(fd, SOL_SOCKET, SO_DOMAIN) == AF_INET);
    CHECK(get_int(fd, SOL_SOCKET, SO_PROTOCOL) == IPPROTO_TCP);

    CHECK(!setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time)));
    time = (struct timeval){0};
    CHECK(!getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &time, &size));
    CHECK(size == sizeof(time) && time.tv_sec == 2 && time.tv_usec == 500000);
    CHECK(!getsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &time, &size));
    CHECK(!time.tv_sec && !time.tv_usec);
    time.tv_usec = 1000000;
    CHECK(FAILS(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time)), EDOM));
    CHECK(FAILS(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &size, 1), EINVAL));

    /* What the driver cannot do is an error */
    CHECK(FAILS(set_int(fd, SOL_SOCKET, 12345, 1), ENOPROTOOPT));
    CHECK(FAILS(get_int(fd, SOL_SOCKET, 12345), ENOPROTOOPT));
    CHECK(FAILS(set_int(fd, IPPROTO_TCP, 12345, 1), ENOPROTOOPT));
    WASI(FAILS(set_int(fd, SOL_SOCKET, SO_REUSEPORT, 1), ENOPROTOOPT));
    WASI(FAILS(set_int(fd, IPPROTO_TCP, TCP_KEEPIDLE, 5), ENOPROTOOPT));
    WASI(FAILS(set_int(fd, IPPROTO_IPV6, IPV6_V6ONLY, 1), ENOPROTOOPT));
    WASI(!set_int(fd, IPPROTO_IPV6, IPV6_V6ONLY, 0));
#ifdef __wasi__
    const struct linger linger = {.l_onoff = 1};
    WASI(FAILS(setsockopt(fd, SOL_SOCKET, SO_LINGER, &linger, sizeof(linger)), ENOPROTOOPT));
    WASI(get_int(fd, IPPROTO_TCP, TCP_NODELAY) == 0);
#endif

    CHECK(!close(fd));

    return 0;
}

TEST test_connection(void)
{
    uint16_t port;
    char text[16] = "";
    struct sockaddr_in address;
    socklen_t size = sizeof(address);
    const int server = start_server(&port);

    CHECK(server >= 0 && !is_ready(server, POLLIN));

    const int client = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!connect(client, LOCAL(port)));
    CHECK(FAILS(connect(client, LOCAL(port)), EISCONN));
    CHECK(!getpeername(client, (struct sockaddr *)&address, &size) && size == sizeof(address));
    CHECK(address.sin_family == AF_INET && ntohs(address.sin_port) == port);
    CHECK(address.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
    CHECK(FAILS(listen(client, 1), EINVAL));
    CHECK(FAILS(bind(client, ADDRESS(INADDR_ANY, 0)), EINVAL));

    /* A small buffer for the address gets only a part of it */
    CHECK(wait_for(server, POLLIN) == POLLIN);
    size = 4;
    memset(&address, 0x55, sizeof(address));
    const int peer = accept(server, (struct sockaddr *)&address, &size);
    CHECK(peer >= 0 && size == sizeof(address) && address.sin_family == AF_INET);
    CHECK(address.sin_addr.s_addr == 0x55555555);
    CHECK(!getpeername(peer, (struct sockaddr *)&address, &size) && size == sizeof(address));
    CHECK(address.sin_family == AF_INET);
    WASI(!address.sin_port && !address.sin_addr.s_addr);
    CHECK(FAILS(connect(peer, LOCAL(port)), EISCONN));

    /* The server is not needed anymore for the clients that it has */
    CHECK(!close(server));

    CHECK(send(client, "hello", 5, MSG_NOSIGNAL) == 5);
    CHECK(recv(peer, text, sizeof(text), 0) == 5 && !memcmp(text, "hello", 5));
    CHECK(write(peer, "world!", 6) == 6);
    CHECK(read(client, text, 5) == 5 && !memcmp(text, "world", 5));
    size = sizeof(address);
    CHECK(recvfrom(client, text, 5, 0, (struct sockaddr *)&address, &size) == 1 && *text == '!' && !size);
    CHECK(sendto(client, "x", 1, 0, NULL, 0) == 1);
    CHECK(read(peer, text, 5) == 1);
    CHECK(send(client, text, 0, 0) == 0);

    /* Flags */
    CHECK(FAILS(recv(client, text, 1, MSG_DONTWAIT), EAGAIN));
    WASI(FAILS(recv(client, text, 1, MSG_PEEK), EOPNOTSUPP));
    CHECK(send(peer, "12", 2, MSG_DONTWAIT) == 2);
    CHECK(wait_for(client, POLLIN) == POLLIN);
    CHECK(recv(client, text, 5, MSG_DONTWAIT) == 2);

    /* One end closes. The other one reads the rest, and then the end. */
    CHECK(send(client, "bye", 3, 0) == 3);
    CHECK(!close(client));
    CHECK(recv(peer, text, sizeof(text), MSG_WAITALL) == 3);
    CHECK(read(peer, text, 5) == 0 && recv(peer, text, 5, 0) == 0);
    CHECK(!close(peer));

    return 0;
}

TEST test_parts(void)
{
    int pair[2];
    char one[4] = "";
    char two[8] = "";
    struct iovec out[] = {{"ab", 2}, {NULL, 0}, {"cdef", 4}};
    struct iovec in[] = {{one, 3}, {two, 3}};
    struct msghdr message = {.msg_iov = out, .msg_iovlen = 3};

    CHECK(!connect_pair(pair));
    CHECK(sendmsg(pair[0], &message, 0) == 6);
    message = (struct msghdr){.msg_iov = in, .msg_iovlen = 2, .msg_flags = 77};
    CHECK(recvmsg(pair[1], &message, MSG_WAITALL) == 6 && !message.msg_flags && !message.msg_controllen);
    CHECK(!memcmp(one, "abc", 4) && !memcmp(two, "def", 4));
    CHECK(writev(pair[1], out, 3) == 6);
    CHECK(wait_for(pair[0], POLLIN) == POLLIN);
    CHECK(readv(pair[0], in, 1) == 3 && !memcmp(one, "abc", 4));
    CHECK(readv(pair[0], in + 1, 1) == 3 && !memcmp(two, "def", 4));

    /* stdio works too */
    FILE *file = fdopen(pair[0], "w");
    CHECK(file && fprintf(file, "%d\n", 1234) == 5 && !fflush(file));
    CHECK(recv(pair[1], two, 5, MSG_WAITALL) == 5 && !memcmp(two, "1234\n", 5));
    CHECK(!fclose(file));
    CHECK(read(pair[1], two, 1) == 0);
    close(pair[1]);

    return 0;
}

/* Without waiting: the three ways to ask for it, and the three ways to know the result */
TEST test_nonblock(void)
{
    uint16_t port;
    int on = 1;
    char byte;
    struct sockaddr_in address;
    socklen_t size = sizeof(address);
    const int server = start_server(&port);

    for (int i = 0; i < 3; i++)
    {
        const int client = socket(AF_INET, SOCK_STREAM | (i ? 0 : SOCK_NONBLOCK), 0);

        CHECK(client >= 0);
        CHECK(i != 1 || !fcntl(client, F_SETFL, fcntl(client, F_GETFL) | O_NONBLOCK));
        CHECK(i != 2 || !ioctl(client, FIONBIO, &on));
        CHECK((fcntl(client, F_GETFL) & (O_NONBLOCK | O_ACCMODE)) == (O_NONBLOCK | O_RDWR));
        CHECK(FAILS(connect(client, LOCAL(port)), EINPROGRESS));
        CHECK(fcntl(client, F_GETFL) & O_NONBLOCK);
        CHECK(wait_for(client, POLLOUT) == POLLOUT);

        if (i == 0)
        {
            CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == 0);
        }
        else if (i == 1)
        {
            CHECK(!connect(client, LOCAL(port)));
        }

        CHECK(!getpeername(client, (struct sockaddr *)&address, &size) && ntohs(address.sin_port) == port);
        /* On Linux, the first one of these after EINPROGRESS returns 0 */
        CHECK(!connect(client, LOCAL(port)) || errno == EISCONN);
        CHECK(FAILS(connect(client, LOCAL(port)), EISCONN));
        CHECK(FAILS(read(client, &byte, 1), EAGAIN));

        /* The new socket does not get the flag of the server */
        CHECK(!fcntl(server, F_SETFL, O_NONBLOCK));
        CHECK(wait_for(server, POLLIN) == POLLIN);
        const int peer = accept4(server, NULL, NULL, i ? 0 : SOCK_NONBLOCK);
        CHECK(peer >= 0 && !(fcntl(peer, F_GETFL) & O_NONBLOCK) == !!i);
        CHECK(FAILS(accept(server, NULL, NULL), EAGAIN));

        /* How much there is. The driver only knows that it is not nothing. */
        int count = -1;
        CHECK(!ioctl(client, FIONREAD, &count) && !count);
        CHECK(write(peer, "abc", 3) == 3 && wait_for(client, POLLIN) == POLLIN);
        CHECK(!ioctl(client, FIONREAD, &count) && count > 0 && count <= 3);

        /* And now with waiting again */
        on = 0;
        CHECK(!ioctl(client, FIONBIO, &on) && !(fcntl(client, F_GETFL) & O_NONBLOCK));
        on = 1;

        close(client);
        close(peer);
    }

    /* A server that is not waiting */
    CHECK(!close(server));
    const int second = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    CHECK(!bind(second, ADDRESS(INADDR_ANY, port)) && !listen(second, 1));
    CHECK(fcntl(second, F_GETFL) & O_NONBLOCK);
    CHECK(FAILS(accept(second, NULL, NULL), EAGAIN));
    CHECK(!close(second));

    return 0;
}

TEST test_refused(void)
{
    uint16_t port = closed_port();
    char byte;
    struct sockaddr_in address;
    socklen_t size = sizeof(address);
    int client = socket(AF_INET, SOCK_STREAM, 0);

    CHECK(FAILS(connect(client, LOCAL(port)), ECONNREFUSED));
    CHECK(FAILS(getpeername(client, (struct sockaddr *)&address, &size), ENOTCONN));
    CHECK(FAILS(connect(client, LOCAL(port)), ECONNREFUSED));

    /* The same socket can try it again with another server */
    const int server = start_server(&port);
    CHECK(server >= 0 && !connect(client, LOCAL(port)));
    CHECK(!close(client) && !close(server));
    port = closed_port();

    /* Without waiting. Only the first question gets the reason. */
    for (int i = 0; i < 3; i++)
    {
        client = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
        CHECK(connect(client, LOCAL(port)) == -1 && (errno == EINPROGRESS || errno == ECONNREFUSED));

        if (errno == EINPROGRESS)
        {
            CHECK(wait_for(client, POLLOUT));

            if (i == 0)
            {
                CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == ECONNREFUSED);
                CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == 0);
            }
            else if (i == 1)
            {
                CHECK(FAILS(read(client, &byte, 1), ECONNREFUSED));
            }

            CHECK(FAILS(getpeername(client, (struct sockaddr *)&address, &size), ENOTCONN));

            /* This does not take the reason away */
            if (i == 2)
            {
                CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == ECONNREFUSED);
                CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == 0);
            }
        }

        CHECK(!close(client));
    }

    return 0;
}

TEST test_poll(void)
{
    enum
    {
        CLIENTS = 2
    };
    uint16_t port;
    char byte;
    const int server = start_server(&port);
    int clients[CLIENTS];
    struct pollfd files[CLIENTS + 1] = {{.fd = server, .events = POLLIN}};

    CHECK(server >= 0);

    for (int i = 0; i < CLIENTS; i++)
    {
        clients[i] = socket(AF_INET, SOCK_STREAM, 0);
        CHECK(!connect(clients[i], LOCAL(port)));
        CHECK(poll(files, i + 1, LONG_TIME) == 1 && files[0].revents == POLLIN);
        files[i + 1] = (struct pollfd){.fd = accept(server, NULL, NULL), .events = POLLIN};
        CHECK(files[i + 1].fd >= 0);
        CHECK(poll(files, i + 2, 0) == 0);
    }

    /* The last one sends first, and only this one is ready */
    for (int i = CLIENTS - 1; i >= 0; i--)
    {
        byte = 'a' + i;
        CHECK(write(clients[i], &byte, 1) == 1);
        CHECK(poll(files, CLIENTS + 1, LONG_TIME) == 1 && files[i + 1].revents == POLLIN);

        fd_set set;
        struct timeval time = {.tv_sec = LONG_TIME / 1000};
        FD_ZERO(&set);
        for (int j = 0; j <= CLIENTS; j++)
        {
            FD_SET(files[j].fd, &set);
        }
        CHECK(select(files[CLIENTS].fd + 1, &set, NULL, NULL, &time) == 1 && FD_ISSET(files[i + 1].fd, &set));

        byte = 0;
        CHECK(read(files[i + 1].fd, &byte, 1) == 1 && byte == 'a' + i);
        CHECK(poll(files, CLIENTS + 1, 0) == 0);
    }

    /* The end is an event too */
    CHECK(!close(clients[0]));
    CHECK(poll(files, CLIENTS + 1, LONG_TIME) == 1 && (files[1].revents & (POLLIN | POLLHUP)));
    CHECK(read(files[1].fd, &byte, 1) == 0);
    CHECK(!close(files[1].fd) && !close(files[2].fd) && !close(clients[1]) && !close(server));

    return 0;
}

static char pattern(size_t position)
{
    return position * 31 + (position >> 8) * 7 + (position >> 16);
}

/* Send and receive on both ends at the same time, as much as is possible each time */
TEST test_large(size_t size)
{
    int pair[2];
    size_t sent[2] = {0};
    size_t received[2] = {0};
    static char buffer[20000];

    CHECK(!connect_pair(pair));

    for (int i = 0; i < 2; i++)
    {
        CHECK(!fcntl(pair[i], F_SETFL, O_NONBLOCK));
    }

    while (received[0] < size || received[1] < size)
    {
        struct pollfd files[2];

        for (int i = 0; i < 2; i++)
        {
            files[i] = (struct pollfd){.fd = pair[i], .events = POLLIN | (sent[i] < size ? POLLOUT : 0)};
        }

        CHECK(poll(files, 2, LONG_TIME) > 0);

        for (int i = 0; i < 2; i++)
        {
            if (files[i].revents & POLLOUT)
            {
                const size_t part = size - sent[i] < sizeof(buffer) ? size - sent[i] : sizeof(buffer);

                for (size_t j = 0; j < part; j++)
                {
                    buffer[j] = pattern(sent[i] + j + i);
                }

                const ssize_t done = send(pair[i], buffer, part, MSG_NOSIGNAL);
                CHECK(done > 0 || errno == EAGAIN);
                sent[i] += done > 0 ? done : 0;
            }

            if (files[i].revents & POLLIN)
            {
                const ssize_t done = recv(pair[i], buffer, sizeof(buffer), 0);

                CHECK(done > 0);
                for (ssize_t j = 0; j < done; j++)
                {
                    CHECK(buffer[j] == pattern(received[i] + j + !i));
                }
                received[i] += done;
            }
        }
    }

    CHECK(received[0] == size && received[1] == size);
    CHECK(!is_ready(pair[0], POLLIN) && !is_ready(pair[1], POLLIN));
    close_pair(pair);

    return 0;
}

/* The other side does not read, until everything is full */
TEST test_full(void)
{
    int pair[2];
    size_t sent = 0;
    size_t received = 0;
    ssize_t done;
    static char buffer[20000];
    const struct timeval time = {.tv_usec = 50000};
    struct iovec parts[] = {{buffer, sizeof(buffer)}, {buffer, sizeof(buffer)}};

    memset(buffer, 'x', sizeof(buffer));
    CHECK(!connect_pair(pair));
    CHECK(!setsockopt(pair[0], SOL_SOCKET, SO_SNDTIMEO, &time, sizeof(time)));

    /* A timeout returns what was done before it. If this was nothing, it is an error. */
    while ((done = sent % 2 ? write(pair[0], buffer, sizeof(buffer)) : writev(pair[0], parts, 2)) > 0)
    {
        sent += done;
    }
    CHECK(errno == EAGAIN && sent);

    /* There can still be room for a little more, but not enough for poll() to say so */
    while ((done = send(pair[0], buffer, sizeof(buffer), MSG_DONTWAIT)) > 0)
    {
        sent += done;
    }
    CHECK(errno == EAGAIN);
    CHECK(!fcntl(pair[0], F_SETFL, O_NONBLOCK));
    while ((done = write(pair[0], buffer, sizeof(buffer))) > 0)
    {
        sent += done;
    }
    CHECK(errno == EAGAIN);

    /* After the other side has read it, there is room again */
    CHECK(!fcntl(pair[1], F_SETFL, O_NONBLOCK));
    while (received < sent)
    {
        CHECK(wait_for(pair[1], POLLIN) == POLLIN);
        done = read(pair[1], buffer, sizeof(buffer));
        CHECK(done > 0);
        received += done;
    }
    CHECK(received == sent);
    CHECK(wait_for(pair[0], POLLOUT) == POLLOUT);
    CHECK(write(pair[0], buffer, 1) == 1);

    close_pair(pair);

    return 0;
}

TEST test_timeout(void)
{
    int pair[2];
    char byte;
    const struct timeval time = {.tv_usec = 50000};
    const struct timeval never = {0};
    uint16_t port;

    CHECK(!connect_pair(pair));
    CHECK(!setsockopt(pair[1], SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time)));

    int64_t start = now();
    CHECK(FAILS(recv(pair[1], &byte, 1, 0), EAGAIN));
    CHECK(FAILS(read(pair[1], &byte, 1), EAGAIN));
    CHECK(now() - start >= 98);

    CHECK(write(pair[0], "ab", 2) == 2);
    CHECK(read(pair[1], &byte, 1) == 1 && recv(pair[1], &byte, 1, 0) == 1 && byte == 'b');
    CHECK(!setsockopt(pair[1], SOL_SOCKET, SO_RCVTIMEO, &never, sizeof(never)));
    CHECK(!close(pair[0]));
    CHECK(read(pair[1], &byte, 1) == 0);
    CHECK(!close(pair[1]));

    const int server = start_server(&port);
    CHECK(!setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, &time, sizeof(time)));
    start = now();
    CHECK(FAILS(accept(server, NULL, NULL), EAGAIN));
    CHECK(now() - start >= 49);

    /* A connection with a timeout that is not needed. Later, the socket waits as usual. */
    const int client = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &(struct timeval){.tv_sec = 10}, sizeof(time)));
    CHECK(!connect(client, LOCAL(port)));
    CHECK(!(fcntl(client, F_GETFL) & O_NONBLOCK));
    CHECK(!close(client) && !close(server));

    const int refused = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!setsockopt(refused, SOL_SOCKET, SO_SNDTIMEO, &(struct timeval){.tv_sec = 10}, sizeof(time)));
    CHECK(FAILS(connect(refused, LOCAL(closed_port())), ECONNREFUSED));
    CHECK(!close(refused));

    return 0;
}

TEST test_end(void)
{
    int pair[2];
    char byte;

    /* Only one direction. The other one still works. */
    CHECK(!connect_pair(pair));
    CHECK(FAILS(shutdown(pair[0], 77), EINVAL));
    if (shutdown(pair[0], SHUT_WR))
    {
        CHECK(errno == ENOTSUP);
        printf("shutdown() is not possible on this system\n");
    }
    else
    {
        CHECK(read(pair[1], &byte, 1) == 0);
        CHECK(FAILS(send(pair[0], "x", 1, MSG_NOSIGNAL), EPIPE));
        CHECK(send(pair[1], "y", 1, 0) == 1);
        CHECK(read(pair[0], &byte, 1) == 1 && byte == 'y');
        CHECK(!shutdown(pair[1], SHUT_RDWR));
        CHECK(read(pair[0], &byte, 1) == 0);
    }
    close_pair(pair);

    /* It closes without reading everything, so what was sent is lost, and this is an error */
    CHECK(!connect_pair(pair));
    CHECK(write(pair[0], "lost", 4) == 4);
    CHECK(wait_for(pair[1], POLLIN) == POLLIN);
    CHECK(!close(pair[1]));
    CHECK(wait_for(pair[0], POLLIN));
    const ssize_t done = read(pair[0], &byte, 1);
    CHECK(done == 0 || (done == -1 && errno == ECONNRESET));
#ifndef __wasi__
    CHECK(done == -1);
#endif
    CHECK(!close(pair[0]));

    return 0;
}

static int lookup(const char *name, const char *service, int family, int flags, struct addrinfo **list)
{
    const struct addrinfo hints = {.ai_family = family, .ai_socktype = SOCK_STREAM, .ai_flags = flags};

    return getaddrinfo(name, service, &hints, list);
}

static uint32_t address_of(const struct addrinfo *info)
{
    return ntohl(((const struct sockaddr_in *)info->ai_addr)->sin_addr.s_addr);
}

TEST test_names(const char *own_name)
{
    struct addrinfo *list;
    char port_text[8];
    uint16_t port;

    CHECK(!lookup("192.0.2.7", "80", AF_UNSPEC, 0, &list));
    CHECK(list->ai_family == AF_INET && list->ai_socktype == SOCK_STREAM && list->ai_protocol == IPPROTO_TCP);
    CHECK(list->ai_addrlen == sizeof(struct sockaddr_in) && !list->ai_next && !list->ai_canonname);
    CHECK(address_of(list) == 0xc0000207);
    CHECK(((struct sockaddr_in *)list->ai_addr)->sin_port == htons(80));
    freeaddrinfo(list);

    CHECK(!lookup(NULL, "81", AF_INET, AI_PASSIVE, &list) && address_of(list) == INADDR_ANY);
    freeaddrinfo(list);
    CHECK(!lookup(NULL, "81", AF_INET, 0, &list) && address_of(list) == INADDR_LOOPBACK);
    freeaddrinfo(list);
    CHECK(!lookup("localhost", "http", AF_INET, AI_CANONNAME, &list) && address_of(list) == INADDR_LOOPBACK);
    CHECK(!strcmp(list->ai_canonname, "localhost"));
    freeaddrinfo(list);

    CHECK(!lookup("2001:db8::5", NULL, AF_UNSPEC, AI_NUMERICHOST, &list) && list->ai_family == AF_INET6);
    CHECK(((struct sockaddr_in6 *)list->ai_addr)->sin6_addr.s6_addr[15] == 5);
    freeaddrinfo(list);

    CHECK(lookup(NULL, NULL, AF_INET, 0, &list) == EAI_NONAME);
    CHECK(lookup("example.com", "80", AF_INET, AI_NUMERICHOST, &list) == EAI_NONAME);
    CHECK(lookup("localhost", "80", AF_INET, AI_NUMERICHOST, &list) == EAI_NONAME);

    /* The number of the interface has 32 bits */
    CHECK(!lookup("fe80::1%4294967295", "80", AF_INET6, AI_NUMERICHOST, &list));
    CHECK(((struct sockaddr_in6 *)list->ai_addr)->sin6_scope_id == UINT32_MAX);
    freeaddrinfo(list);
    CHECK(lookup("fe80::1%4294967296", "80", AF_INET6, AI_NUMERICHOST, &list) == EAI_NONAME);
    CHECK(lookup("127.0.0.1", "http", AF_INET, AI_NUMERICSERV, &list) == EAI_NONAME ||
          lookup("127.0.0.1", "http", AF_INET, AI_NUMERICSERV, &list) == EAI_SERVICE);
    CHECK(lookup("127.0.0.1", "no-such-service", AF_INET, 0, &list) == EAI_SERVICE);
    CHECK(lookup("127.0.0.1", "80", 77, 0, &list) == EAI_FAMILY);
    CHECK(*gai_strerror(EAI_NONAME) && strcmp(gai_strerror(EAI_NONAME), gai_strerror(EAI_FAMILY)));

#ifdef __wasi__
    /* These would be another file of the driver */
    CHECK(lookup("a/../b", "80", AF_INET, 0, &list) == EAI_NONAME);
    CHECK(lookup("a:81", "80", AF_INET, 0, &list) == EAI_NONAME);
    CHECK(lookup("", "80", AF_INET, 0, &list) == EAI_NONAME);
    CHECK(lookup("..", "80", AF_INET, 0, &list) == EAI_NONAME);
    const struct addrinfo udp = {.ai_socktype = SOCK_DGRAM};
    CHECK(getaddrinfo("127.0.0.1", "80", &udp, &list) == EAI_SOCKTYPE);

    /* A name always gets the same address, and another name another one */
    struct addrinfo *second;
    CHECK(!lookup("one.invalid", "80", AF_UNSPEC, 0, &list) && !lookup("two.invalid", "80", AF_UNSPEC, 0, &second));
    CHECK(address_of(list) != address_of(second));
    freeaddrinfo(second);
    CHECK(!lookup("one.invalid", "81", AF_UNSPEC, 0, &second) && address_of(list) == address_of(second));
    freeaddrinfo(second);

    /* The name does not exist. This is only known here, also without waiting. */
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(FAILS(connect(fd, list->ai_addr, list->ai_addrlen), EHOSTUNREACH));
    CHECK(!fcntl(fd, F_SETFL, O_NONBLOCK));
    CHECK(FAILS(connect(fd, list->ai_addr, list->ai_addrlen), EINPROGRESS));
    CHECK(wait_for(fd, POLLOUT));
    CHECK(get_int(fd, SOL_SOCKET, SO_ERROR) == EHOSTUNREACH);
    CHECK(!close(fd));

    /* getpeername() does not take the reason away. Here and not only in test_refused(), because Linux refuses a connection
     * to itself at once. */
    struct sockaddr_in address;
    socklen_t size = sizeof(address);
    fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    CHECK(FAILS(connect(fd, list->ai_addr, list->ai_addrlen), EINPROGRESS));
    CHECK(wait_for(fd, POLLOUT));
    CHECK(FAILS(getpeername(fd, (struct sockaddr *)&address, &size), ENOTCONN));
    CHECK(get_int(fd, SOL_SOCKET, SO_ERROR) == EHOSTUNREACH);
    CHECK(get_int(fd, SOL_SOCKET, SO_ERROR) == 0);
    CHECK(!close(fd));
    freeaddrinfo(list);
#endif

    if (own_name)
    {
        const int server = start_server(&port);

        snprintf(port_text, sizeof(port_text), "%u", port);
        CHECK(server >= 0 && !lookup(own_name, port_text, AF_INET, 0, &list));

        const int client = socket(list->ai_family, list->ai_socktype, list->ai_protocol);
        CHECK(!connect(client, list->ai_addr, list->ai_addrlen));
        const int peer = accept(server, NULL, NULL);
        CHECK(peer >= 0 && write(client, "n", 1) == 1 && read(peer, port_text, 1) == 1 && *port_text == 'n');
        CHECK(!close(peer) && !close(client) && !close(server));
        freeaddrinfo(list);
        printf("The name %s works\n", own_name);
    }

    return 0;
}

TEST test_ip6(void)
{
    struct sockaddr_in6 address = {.sin6_family = AF_INET6};
    struct sockaddr *any = (struct sockaddr *)&address;
    socklen_t size = sizeof(address);
    const int server = socket(AF_INET6, SOCK_STREAM, 0);

    CHECK(server >= 0);
    CHECK(FAILS(connect(server, LOCAL(80)), EAFNOSUPPORT) || errno == EINVAL);
    CHECK(!bind(server, any, size) && !listen(server, 2));
    CHECK(!getsockname(server, any, &size) && size == sizeof(address) && address.sin6_port);

    /* IPv4 clients too */
    const int old = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!connect(old, LOCAL(ntohs(address.sin6_port))));
    CHECK(!close(accept(server, NULL, NULL)) && !close(old));

    const int client = socket(AF_INET6, SOCK_STREAM, 0);
    address.sin6_addr = (struct in6_addr)IN6ADDR_LOOPBACK_INIT;

    if (connect(client, any, size))
    {
        CHECK(errno == EADDRNOTAVAIL || errno == EHOSTUNREACH || errno == ENETUNREACH || errno == ECONNREFUSED ||
              errno == EAFNOSUPPORT);
        printf("There is no IPv6 on this system\n");
        CHECK(!close(client) && !close(server));
        return 0;
    }

    memset(&address, 0, sizeof(address));
    CHECK(!getpeername(client, any, &size) && size == sizeof(address));
    CHECK(address.sin6_family == AF_INET6 && IN6_IS_ADDR_LOOPBACK(&address.sin6_addr));

    const int peer = accept(server, any, &size);
    CHECK(peer >= 0 && size == sizeof(address) && address.sin6_family == AF_INET6);
    address.sin6_family = 0;
    CHECK(!getpeername(peer, any, &size) && address.sin6_family == AF_INET6);
    CHECK(send(client, "6", 1, 0) == 1 && recv(peer, any, 1, 0) == 1);
    CHECK(!close(client) && !close(peer) && !close(server));

    return 0;
}

#ifdef __wasi__
/* accept() and the others also work with a file that the program has opened itself */
TEST test_files(const char *directory)
{
    char path[64];
    const uint16_t port = closed_port();

    snprintf(path, sizeof(path), "%s/tcp-listen/%u", directory, port);
    const int server = open(path, O_RDWR);
    CHECK(server >= 0);
    CHECK(!setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){.tv_usec = 1000}, sizeof(struct timeval)));
    CHECK(FAILS(accept(server, NULL, NULL), EAGAIN));
    CHECK(!setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){0}, sizeof(struct timeval)));

    snprintf(path, sizeof(path), "%s/tcp/127.0.0.1:%u", directory, port);
    const int client = open(path, O_RDWR);
    const int peer = accept(server, NULL, NULL);
    CHECK(client >= 0 && peer >= 0);
    CHECK(get_int(client, SOL_SOCKET, SO_ERROR) == 0);
    CHECK(send(client, "f", 1, 0) == 1 && read(peer, path, 1) == 1);
    CHECK(FAILS(accept(client, NULL, NULL), EINVAL));
    CHECK(!close(client) && !close(peer) && !close(server));

    return 0;
}
#endif

#ifdef __wasi__

/* connect(), bind() and listen() can wait in open(), and another thread can change the socket at this moment. With the
 * linker option --wrap, the library calls this function instead. So the change always happens exactly there, also
 * without threads. */
static void (*during_open)(int fd);
static int changed_fd;

int __real_open(const char *path, int flags, ...);

int __wrap_open(const char *path, int flags, ...)
{
    if (during_open)
    {
        during_open(changed_fd);
    }

    return __real_open(path, flags);
}

static void set_timeout(int fd)
{
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){.tv_usec = 50000}, sizeof(struct timeval));
}

static void set_nonblock(int fd)
{
    fcntl(fd, F_SETFL, O_NONBLOCK);
}

static void clear_nonblock(int fd)
{
    fcntl(fd, F_SETFL, 0);
}

/* Without this, the next function that has to wait would never end */
static bool is_file_nonblock(int fd)
{
    __wasi_fdstat_t stat;

    return !__wasi_fd_fdstat_get(fd, &stat) && (stat.fs_flags & __WASI_FDFLAGS_NONBLOCK);
}

TEST test_change_during_open(void)
{
    static void (*const changes[])(int fd) = {set_timeout, set_nonblock};
    uint16_t port;
    char byte;
    const int server = start_server(&port);

    CHECK(server >= 0);

    for (int i = 0; i < 2; i++)
    {
        const int flag = i ? O_NONBLOCK : 0;

        changed_fd = socket(AF_INET, SOCK_STREAM, 0);
        during_open = changes[i];
        CHECK(!connect(changed_fd, LOCAL(port)));
        during_open = NULL;
        CHECK((fcntl(changed_fd, F_GETFL) & O_NONBLOCK) == flag && is_file_nonblock(changed_fd));
        CHECK(FAILS(recv(changed_fd, &byte, 1, 0), EAGAIN));
        CHECK(!close(changed_fd) && !close(accept(server, NULL, NULL)));

        /* With bind(), and then with listen(), which looks for a free port */
        for (int j = 0; j < 2; j++)
        {
            const uint16_t own_port = j ? 0 : closed_port();

            changed_fd = socket(AF_INET, SOCK_STREAM, 0);
            during_open = changes[i];
            CHECK(!bind(changed_fd, ADDRESS(INADDR_ANY, own_port)) && !listen(changed_fd, 1));
            during_open = NULL;
            CHECK((fcntl(changed_fd, F_GETFL) & O_NONBLOCK) == flag && is_file_nonblock(changed_fd));
            CHECK(FAILS(accept(changed_fd, NULL, NULL), EAGAIN));
            CHECK(!close(changed_fd));
        }
    }

    /* The opposite: the socket has to wait again */
    changed_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    during_open = clear_nonblock;
    CHECK(FAILS(connect(changed_fd, LOCAL(port)), EINPROGRESS));
    during_open = NULL;
    CHECK(!(fcntl(changed_fd, F_GETFL) & O_NONBLOCK) && !is_file_nonblock(changed_fd));
    CHECK(!close(changed_fd) && !close(accept(server, NULL, NULL)) && !close(server));

    return 0;
}

/* After a connection that failed, the program can change its mind before it tries again. The name does not exist, and this
 * is only known after connect(), also if the server would be on the same computer. */
TEST test_change_before_retry(void)
{
    static void (*const changes[])(int fd) = {clear_nonblock, set_nonblock};
    struct addrinfo *list;
    uint16_t port;
    const int server = start_server(&port);

    CHECK(server >= 0 && !lookup("one.invalid", "80", AF_UNSPEC, 0, &list));

    for (int i = 0; i < 2; i++)
    {
        const int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);

        CHECK(FAILS(connect(fd, list->ai_addr, list->ai_addrlen), EINPROGRESS));
        CHECK(wait_for(fd, POLLOUT));
        CHECK(get_int(fd, SOL_SOCKET, SO_ERROR) == EHOSTUNREACH);

        /* The second time, first back and then again */
        clear_nonblock(fd);
        changes[i](fd);

        const int ret = connect(fd, LOCAL(port));

        CHECK(i ? ret < 0 && errno == EINPROGRESS : !ret);
        CHECK(is_file_nonblock(fd) == !!i);
        CHECK((fcntl(fd, F_GETFL) & O_NONBLOCK) == (i ? O_NONBLOCK : 0));
        CHECK(!close(fd) && !close(accept(server, NULL, NULL)));
    }

    freeaddrinfo(list);
    CHECK(!close(server));

    return 0;
}

#endif

/* Each step is done many more times than there can be open files */
TEST test_again(int count)
{
    uint16_t port;
    const int server = start_server(&port);
    const uint16_t closed = closed_port();

    for (int i = 0; i < count; i++)
    {
        const int client = socket(AF_INET, SOCK_STREAM | (i % 2 ? SOCK_NONBLOCK : 0), 0);

        CHECK(client >= 0);

        switch (i % 4)
        {
        case 0:
            CHECK(FAILS(connect(client, LOCAL(closed)), ECONNREFUSED));
            break;
        case 1: /* Closed before the result is known */
            CHECK(connect(client, LOCAL(closed)) == -1);
            break;
        case 2:
            CHECK(!connect(client, LOCAL(port)));
            CHECK(!close(accept(server, NULL, NULL)));
            break;
        default:
            CHECK(FAILS(bind(client, ADDRESS(INADDR_ANY, port)), EADDRINUSE));
            break;
        }

        CHECK(!close(client));
    }

    CHECK(!close(server));

    return 0;
}

#ifdef _REENTRANT

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static bool may_read;

struct reader
{
    int fd;
    size_t size;
};

/* Begins only when the test allows it */
static void *read_all(void *arg)
{
    struct reader *reader = arg;
    char buffer[1000];
    ssize_t done;

    pthread_mutex_lock(&lock);
    while (!may_read)
    {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);

    while ((done = read(reader->fd, buffer, sizeof(buffer))) > 0)
    {
        for (ssize_t i = 0; i < done; i++)
        {
            if (buffer[i] != pattern(reader->size + i))
            {
                return "wrong data";
            }
        }
        reader->size += done;
    }

    if (done)
    {
        perror("read");
        return "error";
    }

    return NULL;
}

static void *accept_one(void *arg)
{
    int *fd = arg;

    *fd = accept(*fd, NULL, NULL);

    return NULL;
}

static void *connect_many(void *arg)
{
    const uint16_t port = *(uint16_t *)arg;

    for (int i = 0; i < 50; i++)
    {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);

        if (fd < 0 || connect(fd, LOCAL(port)) || write(fd, "t", 1) != 1 || close(fd))
        {
            return "error";
        }
    }

    return NULL;
}

TEST test_threads(size_t size)
{
    int pair[2];
    pthread_t threads[2];
    void *result;
    char *data = malloc(size);
    size_t sent = 0;
    ssize_t done = 1;

    CHECK(data);

    /* One call sends everything, also if it has to wait for a slow reader. Everything is full before it reads. */
    CHECK(!connect_pair(pair));
    CHECK(!fcntl(pair[0], F_SETFL, O_NONBLOCK));
    while (done > 0)
    {
        for (size_t i = 0; i < 1000; i++)
        {
            data[i] = pattern(sent + i);
        }
        done = write(pair[0], data, 1000);
        sent += done > 0 ? done : 0;
    }
    CHECK(sent && errno == EAGAIN);
    CHECK(!fcntl(pair[0], F_SETFL, 0));
    for (size_t i = 0; i < size; i++)
    {
        data[i] = pattern(sent + i);
    }

    struct reader reader = {.fd = pair[1]};
    CHECK(!pthread_create(&threads[0], NULL, read_all, &reader));
    pthread_mutex_lock(&lock);
    may_read = true;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&lock);
    CHECK(send(pair[0], data, size, 0) == (ssize_t)size);
    CHECK(!close(pair[0]));
    CHECK(!pthread_join(threads[0], &result));
    if (result || reader.size != sent + size)
    {
        fprintf(stderr, "Read %zu of %zu + %zu bytes: %s\n", reader.size, sent, size, result ? (char *)result : "the end");
        return 1;
    }
    CHECK(!close(pair[1]));
    free(data);

    /* A thread waits for a client. The other functions still work. */
    uint16_t port;
    const int server = start_server(&port);
    int peer = server;
    CHECK(!pthread_create(&threads[0], NULL, accept_one, &peer));
    const int client = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!connect(client, LOCAL(port)));
    CHECK(!pthread_join(threads[0], NULL) && peer >= 0);
    CHECK(!close(client) && !close(peer));

    /* Several threads create sockets */
    for (int i = 0; i < 2; i++)
    {
        CHECK(!pthread_create(&threads[i], NULL, connect_many, &port));
    }
    for (int i = 0; i < 100; i++)
    {
        char byte = 0;
        peer = accept(server, NULL, NULL);
        CHECK(peer >= 0 && read(peer, &byte, 1) == 1 && byte == 't' && !close(peer));
    }
    for (int i = 0; i < 2; i++)
    {
        CHECK(!pthread_join(threads[i], &result) && !result);
    }
    CHECK(!close(server));

    return 0;
}

#endif

#ifdef __wasi__
/* With a network that only allows a part, such as "/net=net,connect" or "/net=net,listen=8000" */
TEST test_limited(const char *allowed)
{
    struct sockaddr_in address = ip4(INADDR_ANY, 8000);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(fd >= 0);

    if (strcmp(allowed, "listen"))
    {
        CHECK(FAILS(bind(fd, (struct sockaddr *)&address, sizeof(address)), EACCES));
    }
    else
    {
        CHECK(!bind(fd, (struct sockaddr *)&address, sizeof(address)));
        CHECK(!listen(fd, 1));
    }

    CHECK(!close(fd));

    return 0;
}
#endif

int main(int argc, char *argv[])
{
#ifdef __wasi__
    if (FAILS(socket(AF_INET, SOCK_STREAM, 0), ENETDOWN))
    {
        printf("There is no network\n");
        return 2;
    }

    if (argc > 2 && !strcmp(argv[1], "--limited"))
    {
        RUN(test_limited(argv[2]));
        printf("Sockets work with a limited network\n");
        return 0;
    }

    RUN(test_files(getenv("OCRE_NETWORK") ? getenv("OCRE_NETWORK")
                      : access("/dev/network", F_OK) ? "/net" : "/dev/network"));
#else
    signal(SIGPIPE, SIG_IGN);

    /* In Ocre, there are always fewer than this. Here, the system can allow more, and then count_sockets() does not find the
     * limit. */
    struct rlimit limit;
    CHECK(!getrlimit(RLIMIT_NOFILE, &limit));
    if (limit.rlim_cur > MAX_SOCKETS)
    {
        limit.rlim_cur = MAX_SOCKETS;
        CHECK(!setrlimit(RLIMIT_NOFILE, &limit));
    }
#endif

    const int count = count_sockets();
    CHECK(count > 4 && errno == EMFILE);

    RUN(test_errors());
    RUN(test_options());
    RUN(test_connection());
    RUN(test_parts());
    RUN(test_nonblock());
    RUN(test_refused());
    RUN(test_poll());
    RUN(test_full());
    RUN(test_timeout());
    RUN(test_end());
    RUN(test_names(argc > 1 ? argv[1] : NULL));
    RUN(test_ip6());
#ifdef __wasi__
    RUN(test_change_during_open());
    RUN(test_change_before_retry());
#endif

    /* A system with few sockets is also a slow one */
    RUN(test_large(count > 100 ? 8 << 20 : 100000));
    RUN(test_again(count > 100 ? 1200 : 40));

#ifdef _REENTRANT
    RUN(test_threads(1 << 20));
    printf("TCP sockets work, with threads\n");
#else
    printf("TCP sockets work\n");
#endif

    CHECK(count_sockets() == count);

    return 0;
}
