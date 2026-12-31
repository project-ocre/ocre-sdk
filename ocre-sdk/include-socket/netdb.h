/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_NETDB_H
#define OCRE_NETDB_H

/**
 * @file netdb.h
 * @brief getaddrinfo() for the TCP sockets of this library
 *
 * Ocre finds the address of a name when the program connects to it, and not before. So the address of a name is one that
 * only connect() of the same program understands.
 */

#include <netinet/in.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* The numbers are the ones of wasi_socket_ext.h */

#define AI_PASSIVE 0x01
#define AI_CANONNAME 0x02
#define AI_NUMERICHOST 0x04
#define AI_V4MAPPED 0x08
#define AI_ALL 0x10
#define AI_ADDRCONFIG 0x20
#define AI_NUMERICSERV 0x400

#define EAI_BADFLAGS -1
#define EAI_NONAME -2
#define EAI_AGAIN -3
#define EAI_FAIL -4
#define EAI_FAMILY -6
#define EAI_SOCKTYPE -7
#define EAI_SERVICE -8
#define EAI_MEMORY -10
#define EAI_SYSTEM -11
#define EAI_OVERFLOW -12

    struct addrinfo
    {
        int ai_flags;
        int ai_family;
        int ai_socktype;
        int ai_protocol;
        socklen_t ai_addrlen;
        struct sockaddr *ai_addr;
        char *ai_canonname;
        struct addrinfo *ai_next;
    };

    /**
     * @brief Get the address for a name and a port
     * @param name A name, an address, or NULL for this device
     * @param service A port. The only names are "http" and "https". Can be NULL
     * @param hints Can be NULL
     * @param result Where to store the list, for freeaddrinfo()
     * @return 0, or one of the errors above. It is also 0 if the name does not exist: then connect() fails.
     */
    int getaddrinfo(const char *__restrict name, const char *__restrict service,
                    const struct addrinfo *__restrict hints, struct addrinfo **__restrict result);
    void freeaddrinfo(struct addrinfo *list);
    const char *gai_strerror(int error);

#ifdef __cplusplus
}
#endif
#endif
