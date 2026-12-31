/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */
#ifndef OCRE_SOCKET_NAMES_H
#define OCRE_SOCKET_NAMES_H

/* Only for the library ocre_socket. The names of getaddrinfo(), and the addresses that stand for them. */

#include <netinet/in.h>

/* Set the address that stands for the name, in the family of the address. It is always the same one for a name. Returns
 * -1 with errno. */
int ocre_socket_add_name(const char *name, struct sockaddr *address);

#endif
