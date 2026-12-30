/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Blinks a LED. The container does not know which one it is, or how fast: the command that creates it decides this.
 *
 * /dev/led/value  0 or 1
 * /dev/tick       A line each time that the LED has to change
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
    int led = open("/dev/led/value", O_WRONLY);
    if (led < 0)
    {
        perror("/dev/led/value");
        return 1;
    }

    FILE *tick = fopen("/dev/tick", "r+");
    if (!tick)
    {
        perror("/dev/tick");
        return 1;
    }

    int count;

    for (count = 0; wait_for_tick(tick, count == 0); count++)
    {
        const char *level = count % 2 ? "0" : "1";

        /* Always at the beginning, so that it also works with a usual file */
        if (pwrite(led, level, 1, 0) != 1)
        {
            perror("/dev/led/value");
            return 1;
        }

        printf("LED: %s\n", level);
        fflush(stdout);
    }

    if (count == 0 || ferror(tick))
    {
        perror("/dev/tick");
        return 1;
    }

    return 0;
}
