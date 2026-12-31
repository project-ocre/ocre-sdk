/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_SYS_SOCKET_H
#define OCRE_SYS_SOCKET_H

/**
 * @file socket.h
 * @brief The header of the C library, and the functions for TCP sockets, which WASI does not have
 *
 * The functions use the virtual files of the driver "net", so create the container with "-D /dev/network=net". What is
 * different from other systems is in the README of the Ocre SDK.
 */

#include_next <sys/socket.h>

#include <sys/uio.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* The numbers of the options are the ones of wasi_socket_ext.h */

#define SO_REUSEADDR 2
#define SO_ERROR 4
#define SO_BROADCAST 6
#define SO_SNDBUF 7
#define SO_RCVBUF 8
#define SO_KEEPALIVE 9
#define SO_LINGER 13
#define SO_REUSEPORT 15
#define SO_RCVTIMEO 20
#define SO_SNDTIMEO 21
#define SO_ACCEPTCONN 30
#define SO_PROTOCOL 38
#define SO_DOMAIN 39

#define SOMAXCONN 128

#define MSG_DONTWAIT 0x0040
#define MSG_NOSIGNAL 0x4000 /**< No effect: WASI has no SIGPIPE */

    /**
     * @brief Create a TCP socket
     * @param domain AF_INET or AF_INET6
     * @param type SOCK_STREAM, also with SOCK_NONBLOCK and SOCK_CLOEXEC
     * @param protocol 0 or IPPROTO_TCP
     * @return File descriptor, or -1 with errno. ENETDOWN means that the container has no network. EPROTONOSUPPORT is
     * for everything that is not TCP, such as UDP.
     */
    int socket(int domain, int type, int protocol);

    int bind(int fd, const struct sockaddr *address, socklen_t size);
    int connect(int fd, const struct sockaddr *address, socklen_t size);
    int listen(int fd, int backlog);

    int getsockname(int fd, struct sockaddr *__restrict address, socklen_t *__restrict size);
    int getpeername(int fd, struct sockaddr *__restrict address, socklen_t *__restrict size);

    int setsockopt(int fd, int level, int option, const void *value, socklen_t size);

    ssize_t sendto(int fd, const void *data, size_t size, int flags, const struct sockaddr *address,
                   socklen_t address_size);
    ssize_t recvfrom(int fd, void *__restrict data, size_t size, int flags, struct sockaddr *__restrict address,
                     socklen_t *__restrict address_size);
    ssize_t sendmsg(int fd, const struct msghdr *message, int flags);
    ssize_t recvmsg(int fd, struct msghdr *message, int flags);

#ifdef __cplusplus
}
#endif
#endif
