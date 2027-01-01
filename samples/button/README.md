# button

A program that counts how many times a button was pressed.

It shows how a container waits for something that happens outside. There are no callbacks: a read waits until the button is pressed. Use it as the start for a program with a button, a switch or a sensor that is only on or off.

## What it needs

| Need | File | Why |
|------|------|-----|
| `button`, required | `/dev/button`, with the driver [`gpio`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md) and its option `edge=rising` | The button. The program reads `/dev/button/edge` and `/dev/button/value` |

A container has no pins until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  button   /dev/button   pin,edge   The button. Use edge=rising
```

The example that Ocre shows after this has `edge=both`. This also works, but the program then also wakes up each time that the button is released. `edge=rising` is enough.

It runs on Linux, NuttX and Zephyr. The image has 32 KB. There has to be a button:

| Where | Is there a button? |
|-------|--------------------|
| ESP32-S3-DevKitC-1 and Pimoroni Pico Plus 2 W, with NuttX or Zephyr | Yes, the BOOT button. Its name is `sw0` |
| B-U585I-IOT02A, with Zephyr | Yes, the user button. Its name is `sw0` |
| Simulator of NuttX | Yes, `sw0` is connected to the LED `led0` |
| Simulator of Zephyr | No. There is no name `sw0`, and nothing changes the level of an input |
| Linux | Only on a computer with pins, such as a Raspberry Pi, with your own button |

## Run it

### On a board

With NuttX and Zephyr, the command is the same:

```sh
ocre run --rm -D /dev/button=gpio,name=sw0,edge=rising ghcr.io/project-ocre/samples/button:edge
```

- `-D PATH=DRIVER,OPTIONS` puts a virtual file into the container. Here, `/dev/button` is the pin with the name `sw0`.
- `edge=rising` adds the file `edge`, where a read waits until the button is pressed.
- `--rm` removes the container when it ends. Then another container can have the button.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

### In the simulator of NuttX

In the [simulator](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/simulator.md), the button is pressed while the LED `led0` is on. So the sample [blink](../blink/README.md) can press it:

```sh
ocre run -d -n button -D /dev/button=gpio,name=sw0,edge=rising ghcr.io/project-ocre/samples/button:edge
ocre run --rm -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 ghcr.io/project-ocre/samples/blink:edge
```

`-d` runs the first container in the background, and `-n button` is its name. Stop blink with Ctrl-C after some seconds, and look at the output of the first one:

```sh
ocre logs button
```

At the end, stop and remove it:

```sh
ocre stop button
ocre rm button
```

### On Linux

For example, this is for a button between the pin 27 of a Raspberry Pi and the ground:

```sh
ocre run --rm -D /dev/button=gpio,port=gpiochip0,pin=27,low,pull=up,edge=rising ghcr.io/project-ocre/samples/button:edge
```

- `port` and `pin` say which pin it is. [Here](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md#names-and-ports-on-linux) is how to find them.
- `low` means that the button is pressed when the pin is low.
- `pull=up` enables the resistor that the button needs.

On a board, you do not need the last two with `name`, because the firmware already knows this.

## What you see

Nothing, until you press the button. Then there is a new line each time:

```
Pressed: 1
Pressed: 2
Pressed: 3
```

Ctrl-C stops the program.

| If this happens | The reason is |
|-----------------|---------------|
| `This board does not have a pin with the name 'sw0'` | The firmware has no such name, as in the simulator of Zephyr |
| `There is no GPIO port 'gpiochip0'` | This computer has no pins, or the chip has another name |
| `A container already has ...`, and the pin | Each pin belongs to [one container](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md#one-container-for-each-pin), also while it is stopped. Remove the other one with `ocre rm` |
| One press is counted twice | The contacts of this button bounce for more than 20 ms. [How it works](#how-it-works) shows where to change the time |

## How it works

[`main.c`](main.c) opens `/dev/button/edge`, where each `read()` waits for the next change, and `/dev/button/value`, which says if the button is pressed now:

```c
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
```

A mechanical button does not change only once: its contacts open and close several times in some milliseconds. So the program waits for 20 ms, and then takes away what has happened in this time. With `O_NONBLOCK`, this second `read()` does not wait if there is nothing.

The contacts also bounce when the button is released. So the program then looks at the value, and only counts if the button is still pressed. A press that is shorter than 20 ms does not count.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "button:/dev/button=pin,edge,about=The button. Use edge=rising"
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target button
```

The image is `build/images/button.tar`. [Load it on the board](../../README.md#on-a-board) with the name `button`, and run it there:

```sh
ocre run --rm -D /dev/button=gpio,name=sw0,edge=rising button
```

Some ideas:

- **Change a LED with each press:** open `/dev/led/value` for writing, as in [blink](../blink/README.md), and write `toggle` to it after `fflush()`. Add `"led:/dev/led=pin,out"` to `NEEDS`, and `-D /dev/led=gpio,name=led0,out` to the command. In the simulator of NuttX, use `-D /dev/led=gpio,port=gpio0,pin=1,out`, because there `led0` is the button.
- **Tell another container:** open a topic, and send a message with each press, as the [publisher](../messaging/README.md) does.
- **Wait for more than the button:** `poll()` can wait for the button and for other files, such as a timer.
