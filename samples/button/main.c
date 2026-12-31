/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Counts how many times a button was pressed. There are no callbacks: the program waits until something happens.
 *
 * /dev/button/edge   Each read waits for the next change
 * /dev/button/value  1 while the button is pressed, and 0 if not
 */

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    int button = open("/dev/button/edge", O_RDONLY);
    int value = open("/dev/button/value", O_RDONLY);
    if (button < 0 || value < 0)
    {
        perror("/dev/button");
        return 1;
    }

    int count = 0;
    char level[2];

    while (read(button, level, sizeof(level)) > 0)
    {
        /* A mechanical button bounces: ignore what happens in the next 20 ms */
        usleep(20000);
        fcntl(button, F_SETFL, O_NONBLOCK);
        read(button, level, sizeof(level));
        fcntl(button, F_SETFL, 0);

        if (pread(value, level, sizeof(level), 0) <= 0)
        {
            perror("/dev/button/value");
            return 1;
        }

        /* It also bounces when it is released, but then it is not pressed after this time */
        if (level[0] == '1')
        {
            printf("Pressed: %d\n", ++count);
            fflush(stdout);
        }
    }

    perror("/dev/button/edge");

    return 1;
}
