/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Shows the messages of all the topics, and from which topic each one is. It does not have to know their names.
 *
 * /dev/bus/.all  Each read is one message. Its first line is the name of the topic
 */

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
    int all = open("/dev/bus/.all", O_RDONLY);
    if (all < 0)
    {
        perror("/dev/bus/.all");
        return 1;
    }

    /* The longest name of a topic, the end of its line, the longest message, and the end of the text */
    char text[64 + 1 + 1024 + 1];
    ssize_t size;

    while ((size = read(all, text, sizeof(text) - 1)) > 0)
    {
        text[size] = '\0';

        char *message = strchr(text, '\n');
        if (!message)
        {
            fprintf(stderr, "/dev/bus/.all: There is no topic\n");
            return 1;
        }

        *message++ = '\0';
        printf("%s: %s\n", text, message);
        fflush(stdout);
    }

    perror("/dev/bus/.all");

    return 1;
}
