/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Sends a message regularly. It does not know the name of its topic: the command that creates the container chooses it.
 * So this program can run several times, each time with another topic.
 *
 * /dev/tick   A line each time that it has to send a message
 * /dev/topic  Each write is one message
 */

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int topic = open("/dev/topic", O_WRONLY);
    if (topic < 0)
    {
        perror("/dev/topic");
        return 1;
    }

    FILE *tick = fopen("/dev/tick", "r");
    if (!tick)
    {
        perror("/dev/tick");
        return 1;
    }

    char line[32];
    int count;

    for (count = 1; fgets(line, sizeof(line), tick); count++)
    {
        if (dprintf(topic, "Message %d", count) < 0)
        {
            perror("/dev/topic");
            return 1;
        }
    }

    /* A timer without an option does not run */
    if (count == 1)
    {
        fprintf(stderr, "/dev/tick: The timer does not run. Give it the option every, such as timer,every=1s\n");
        return 1;
    }

    return 0;
}
