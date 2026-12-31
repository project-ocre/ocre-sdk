/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */

/* getaddrinfo() for the sockets of socket.c. The driver net only finds a name when the file is opened, and does not tell
 * the address. So a name gets an address that stands for it, and connect() uses the name again. */

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "socket_names.h"

/* The longest name in DNS */
#define MAX_NAME 253

#define KNOWN_FLAGS                                                                                                    \
    (AI_PASSIVE | AI_CANONNAME | AI_NUMERICHOST | AI_V4MAPPED | AI_ALL | AI_ADDRCONFIG | AI_NUMERICSERV)

/* What getaddrinfo() returns is one block of memory */
struct result
{
    struct addrinfo info;
    union
    {
        struct sockaddr any;
        struct sockaddr_in ip4;
        struct sockaddr_in6 ip6;
    } address;
    char name[];
};

/* Returns -1 if it is not a port */
static int parse_service(const char *service, bool only_numbers)
{
    unsigned int port = 0;

    if (!service)
    {
        return 0;
    }

    if (!only_numbers && !strcmp(service, "http"))
    {
        return 80;
    }

    if (!only_numbers && !strcmp(service, "https"))
    {
        return 443;
    }

    if (!*service)
    {
        return -1;
    }

    for (const char *c = service; *c; c++)
    {
        if (*c < '0' || *c > '9' || (port = port * 10 + (*c - '0')) > 65535)
        {
            return -1;
        }
    }

    return port;
}

static bool is_name(const char *name)
{
    const size_t size = strlen(name);

    /* These would be another path or another port for the driver */
    return size && size <= MAX_NAME && !strpbrk(name, "/:[]") && strcmp(name, ".") && strcmp(name, "..");
}

/* Reads "fe80::1%2". The number is the interface. */
static bool parse_ip6(const char *text, struct sockaddr_in6 *address)
{
    char copy[INET6_ADDRSTRLEN];
    const char *scope = strchr(text, '%');
    const size_t size = scope ? (size_t)(scope - text) : strlen(text);

    if (size >= sizeof(copy))
    {
        return false;
    }

    memcpy(copy, text, size);
    copy[size] = '\0';

    if (scope)
    {
        char *end;
        const unsigned long long number = strtoull(scope + 1, &end, 10);

        if (scope[1] < '0' || scope[1] > '9' || *end || number > UINT32_MAX)
        {
            return false;
        }

        address->sin6_scope_id = number;
    }

    return inet_pton(AF_INET6, copy, &address->sin6_addr) == 1;
}

/* Sets the family and the address. family is what the program wants, or AF_UNSPEC. */
static int find_address(const char *name, int family, int flags, struct result *result)
{
    struct in_addr ip4 = {.s_addr = htonl(flags & AI_PASSIVE ? INADDR_ANY : INADDR_LOOPBACK)};
    struct sockaddr_in6 ip6 = {.sin6_addr = IN6ADDR_LOOPBACK_INIT};

    /* These do not need anybody who knows names. But with AI_NUMERICHOST, "localhost" is a name as all the others. */
    const bool is_local = !name || (!(flags & AI_NUMERICHOST) && !strcmp(name, "localhost"));
    const bool is_ip4 = is_local ? family != AF_INET6 : inet_aton(name, &ip4);
    const bool is_ip6 = is_local ? family == AF_INET6 : !is_ip4 && parse_ip6(name, &ip6);

    if (name && is_local)
    {
        ip4.s_addr = htonl(INADDR_LOOPBACK);
    }
    else if (!name && (flags & AI_PASSIVE))
    {
        memset(&ip6.sin6_addr, 0, sizeof(ip6.sin6_addr));
    }

    if (is_ip4 && family == AF_INET6)
    {
        if (!(flags & AI_V4MAPPED))
        {
            return EAI_NONAME;
        }

        memset(&ip6.sin6_addr, 0, sizeof(ip6.sin6_addr));
        memset(&ip6.sin6_addr.s6_addr[10], 0xff, 2);
        memcpy(&ip6.sin6_addr.s6_addr[12], &ip4, sizeof(ip4));
    }
    else if (is_ip6 && family == AF_INET)
    {
        return EAI_NONAME;
    }

    result->address.any.sa_family = is_ip6 || family == AF_INET6 ? AF_INET6 : AF_INET;

    if (!is_ip4 && !is_ip6)
    {
        if ((flags & AI_NUMERICHOST) || !is_name(name))
        {
            return EAI_NONAME;
        }

        return ocre_socket_add_name(name, &result->address.any) ? EAI_MEMORY : 0;
    }

    if (result->address.any.sa_family == AF_INET)
    {
        result->address.ip4.sin_addr = ip4;
    }
    else
    {
        result->address.ip6.sin6_addr = ip6.sin6_addr;
        result->address.ip6.sin6_scope_id = ip6.sin6_scope_id;
    }

    return 0;
}

int getaddrinfo(const char *restrict name, const char *restrict service, const struct addrinfo *restrict hints,
                struct addrinfo **restrict list)
{
    const int flags = hints ? hints->ai_flags : 0;
    const int family = hints ? hints->ai_family : AF_UNSPEC;
    const int port = parse_service(service, flags & AI_NUMERICSERV);

    if (!name && !service)
    {
        return EAI_NONAME;
    }

    if ((flags & ~KNOWN_FLAGS) || ((flags & AI_CANONNAME) && !name))
    {
        return EAI_BADFLAGS;
    }

    if (family != AF_UNSPEC && family != AF_INET && family != AF_INET6)
    {
        return EAI_FAMILY;
    }

    /* Only TCP */
    if (hints && ((hints->ai_socktype && hints->ai_socktype != SOCK_STREAM) ||
                  (hints->ai_protocol && hints->ai_protocol != IPPROTO_TCP)))
    {
        return EAI_SOCKTYPE;
    }

    if (port < 0)
    {
        return EAI_SERVICE;
    }

    const size_t name_size = flags & AI_CANONNAME ? strlen(name) + 1 : 0;
    struct result *result = calloc(1, sizeof(*result) + name_size);

    if (!result)
    {
        return EAI_MEMORY;
    }

    const int error = find_address(name, family, flags, result);

    if (error)
    {
        free(result);
        return error;
    }

    const bool is_ip4 = result->address.any.sa_family == AF_INET;

    if (is_ip4)
    {
        result->address.ip4.sin_port = htons(port);
    }
    else
    {
        result->address.ip6.sin6_port = htons(port);
    }

    if (name_size)
    {
        memcpy(result->name, name, name_size);
        result->info.ai_canonname = result->name;
    }

    result->info.ai_flags = flags;
    result->info.ai_family = result->address.any.sa_family;
    result->info.ai_socktype = SOCK_STREAM;
    result->info.ai_protocol = IPPROTO_TCP;
    result->info.ai_addr = &result->address.any;
    result->info.ai_addrlen = is_ip4 ? sizeof(result->address.ip4) : sizeof(result->address.ip6);

    *list = &result->info;

    return 0;
}

void freeaddrinfo(struct addrinfo *list)
{
    /* There is always only one, and it is at the beginning of the block */
    free(list);
}

const char *gai_strerror(int error)
{
    switch (error)
    {
    case 0:
        return "Success";
    case EAI_BADFLAGS:
        return "Invalid flags";
    case EAI_NONAME:
        return "Name does not resolve";
    case EAI_AGAIN:
        return "Try again";
    case EAI_FAIL:
        return "Non-recoverable error";
    case EAI_FAMILY:
        return "Unrecognized address family or invalid length";
    case EAI_SOCKTYPE:
        return "Unrecognized socket type";
    case EAI_SERVICE:
        return "Unrecognized service";
    case EAI_MEMORY:
        return "Out of memory";
    case EAI_SYSTEM:
        return "System error";
    case EAI_OVERFLOW:
        return "Overflow";
    default:
        return "Unknown error";
    }
}
