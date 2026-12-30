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
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

/* Waits for the timer. If the command that runs this gives no time, the timer does not run, and the first read is the
 * end of the file. Then this program starts it. */
static bool wait_for_tick(FILE *tick, bool first)
{
    char line[32];

    if (fgets(line, sizeof(line), tick))
    {
        return true;
    }

    if (!first || ferror(tick))
    {
        return false;
    }

    clearerr(tick);

    return fputs("every 1s\n", tick) >= 0 && !fflush(tick) && fgets(line, sizeof(line), tick);
}

int main(void)
{
    int topic = open("/dev/topic", O_WRONLY);
    if (topic < 0)
    {
        perror("/dev/topic");
        return 1;
    }

    FILE *tick = fopen("/dev/tick", "r+");
    if (!tick)
    {
        perror("/dev/tick");
        return 1;
    }

    int count;

    for (count = 1; wait_for_tick(tick, count == 1); count++)
    {
        if (dprintf(topic, "Message %d", count) < 0)
        {
            perror("/dev/topic");
            return 1;
        }
    }

    if (count == 1 || ferror(tick))
    {
        perror("/dev/tick");
        return 1;
    }

    return 0;
}
