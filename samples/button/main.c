/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Counts how many times a button was pressed. There are no callbacks: the program waits until something happens.
 *
 * /dev/button/edge  Each read waits for the next time, and returns 1, or 0 if the button is not pressed anymore
 */

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int button = open("/dev/button/edge", O_RDONLY);
    if (button < 0)
    {
        perror("/dev/button/edge");
        return 1;
    }

    char level[2];

    for (int count = 1; read(button, level, sizeof(level)) > 0; count++)
    {
        printf("Pressed: %d\n", count);
        fflush(stdout);

        /* A mechanical button bounces: ignore what happens in the next 20 ms */
        usleep(20000);
        fcntl(button, F_SETFL, O_NONBLOCK);
        read(button, level, sizeof(level));
        fcntl(button, F_SETFL, 0);
    }

    perror("/dev/button/edge");

    return 1;
}
