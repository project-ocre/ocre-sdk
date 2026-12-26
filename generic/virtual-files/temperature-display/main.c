/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Shows the temperatures that temperature-sensor sends, and says when there are no new ones.
 *
 * /dev/temperature  Each read is one message
 */

#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int temperature = open("/dev/temperature", O_RDONLY);
    if (temperature < 0)
    {
        perror("/dev/temperature");
        return 1;
    }

    for (;;)
    {
        /* Timers, connections and other files could be in the same list */
        struct pollfd file = {.fd = temperature, .events = POLLIN};
        int ready = poll(&file, 1, 3000);

        if (!ready)
        {
            printf("There is no new temperature\n");
        }
        else
        {
            char text[1024];
            ssize_t size = ready > 0 ? read(temperature, text, sizeof(text)) : -1;

            if (size < 0)
            {
                perror("/dev/temperature");
                return 1;
            }

            printf("It is %.*s degrees\n", (int)size, text);
        }

        fflush(stdout);
    }
}
