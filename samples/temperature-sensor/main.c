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
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int temperature = open("/dev/temperature", O_WRONLY);
    if (temperature < 0)
    {
        perror("/dev/temperature");
        return 1;
    }

    FILE *tick = fopen("/dev/tick", "r");
    if (!tick)
    {
        perror("/dev/tick");
        return 1;
    }

    char line[32];

    for (int tenths = 200; fgets(line, sizeof(line), tick); tenths = tenths < 250 ? tenths + 1 : 200)
    {
        /* There is no real sensor in this example */
        if (dprintf(temperature, "%d.%d", tenths / 10, tenths % 10) < 0)
        {
            perror("/dev/temperature");
            return 1;
        }
    }

    return 0;
}
