/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Sends a temperature to everybody who is interested. It does not know who this is, or if there is anybody.
 *
 * /dev/tick         A line each time that there is a new value
 * /dev/temperature  Each write is one message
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
    int temperature = open("/dev/temperature", O_WRONLY);
    if (temperature < 0)
    {
        perror("/dev/temperature");
        return 1;
    }

    FILE *tick = fopen("/dev/tick", "r+");
    if (!tick)
    {
        perror("/dev/tick");
        return 1;
    }

    unsigned int count;

    for (count = 0; wait_for_tick(tick, count == 0); count++)
    {
        /* There is no real sensor in this example: from 20.0 to 25.0, and again */
        int tenths = 200 + count % 51;

        if (dprintf(temperature, "%d.%d", tenths / 10, tenths % 10) < 0)
        {
            perror("/dev/temperature");
            return 1;
        }
    }

    if (count == 0 || ferror(tick))
    {
        perror("/dev/tick");
        return 1;
    }

    return 0;
}
