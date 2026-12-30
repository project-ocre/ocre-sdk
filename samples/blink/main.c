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
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int led = open("/dev/led/value", O_WRONLY);
    if (led < 0)
    {
        perror("/dev/led/value");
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

    for (count = 0; fgets(line, sizeof(line), tick); count++)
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

    /* A timer without an option does not run */
    if (count == 0)
    {
        fprintf(stderr, "/dev/tick: The timer does not run. Give it the option every, such as timer,every=1s\n");
        return 1;
    }

    return 0;
}
