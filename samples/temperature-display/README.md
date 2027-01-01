# temperature-display

A program that shows the temperatures from a topic, and says when there are no new ones.

It shows how a container waits for messages with `poll()`, but not forever. It gets them from the sample [temperature-sensor](../temperature-sensor/README.md). Use it as the start for a program that reacts to the values of other containers, and that has to notice when they stop.

## What it needs

| Need | File | Why |
|------|------|-----|
| `temperature`, required | `/dev/temperature`, with the driver [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) and its options `topic` and `ro` | Each read is one message |

A container cannot read messages until you allow it. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  temperature   /dev/temperature   topic,ro   The topic where temperature-sensor sends the temperature
For example:
  ocre run -D /dev/temperature=messages,topic=NAME,ro ghcr.io/project-ocre/samples/temperature-display:edge
```

It runs on Linux, NuttX and Zephyr. The image has 31 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /dev/temperature=messages,topic=temperature,ro ghcr.io/project-ocre/samples/temperature-display:edge
```

- `-D PATH=DRIVER,OPTIONS` puts a virtual file into the container. Here, `/dev/temperature` is the topic with the name `temperature`.
- `ro` means that the container can only read it.
- `--rm` removes the container when it ends.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

This is only the display. The page of [temperature-sensor](../temperature-sensor/README.md#run-it) runs both together.

## What you see

Without a sensor, there is this line every three seconds:

```
There is no new temperature
There is no new temperature
```

With a sensor, there is a line for each value:

```
It is 20.0 degrees
It is 20.1 degrees
It is 20.2 degrees
```

Ctrl-C stops the program. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background, as in the page of [temperature-sensor](../temperature-sensor/README.md#run-it).

If the sensor runs, but the display says that there is no new temperature, compare the names after `topic=`. They have to be the same.

## How it works

[`main.c`](main.c) waits with `poll()`, for at most 3000 milliseconds. The result is 0 if there was no message in this time:

```c
/* Timers, connections and other files could be in the same list */
struct pollfd file = {.fd = temperature, .events = POLLIN};
int ready = poll(&file, 1, 3000);

if (!ready)
{
    printf("There is no new temperature\n");
}
```

Otherwise, `read()` returns exactly one message. The buffer has 1024 bytes, because this is the size of the largest one. A message is not a string of C: it has no zero at its end. So the program prints it with `%.*s` and its size.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "temperature:/dev/temperature=topic,ro,about=The topic where temperature-sensor sends the temperature"
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target temperature-display
ocre load -t temperature-display build/images/temperature-display.tar
ocre run --rm -D /dev/temperature=messages,topic=temperature,ro temperature-display
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Another time:** change the `3000` of `poll()`. It should be longer than the time between two values.
- **Two topics:** open a second file, such as `/dev/humidity`, and add it to the list of `poll()`. It also needs a line in `NEEDS`, and one more `-D`.
- **A LED as an alarm:** write `1` to `/dev/led/value` if the temperature is too high. The sample [blink](../blink/README.md) shows how to use a LED.
