# temperature-sensor

A program that sends a temperature to a topic, again and again.

It shows how a container gives its values to others: it does not know who gets them, or if there is anybody. The sample [temperature-display](../temperature-display/README.md) shows them. The two containers do not know each other, and do not need a network.

There is no real sensor: the values begin with 20.0, and each one is 0.1 higher. After 25.0, they begin again. Use it as the start for a program with a real one, or to test a program that gets values.

## What it needs

| Need | File | Why |
|------|------|-----|
| `temperature`, required | `/dev/temperature`, with the driver [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) and its options `topic` and `wo` | Each write is one message |
| `tick` | `/dev/tick`, with the driver [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | It says when to send a value. Ocre [adds it by itself](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#automatic-mounts), and then there is one each second |

A container cannot send messages until you allow it. So without the first file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  temperature   /dev/temperature   topic,wo   Where to send the temperature
For example:
  ocre run -D /dev/temperature=messages,topic=NAME,wo ghcr.io/project-ocre/samples/temperature-sensor:edge
```

It runs on Linux, NuttX and Zephyr. The image has 32 KB.

## Run it

The commands are the same on all the systems. This runs the sensor together with the display. The display starts first, because nobody keeps the values that were sent before:

```sh
ocre run -d -n display -D /dev/temperature=messages,topic=temperature,ro ghcr.io/project-ocre/samples/temperature-display:edge
ocre run -d -n sensor -D /dev/temperature=messages,topic=temperature,wo -D /dev/tick=timer,every=1s ghcr.io/project-ocre/samples/temperature-sensor:edge
```

- `-d` runs a container in the background, and `-n` is its name for the other commands.
- `-D PATH=DRIVER,OPTIONS` puts a virtual file into the container.
- `topic=temperature` is the name of the topic. It has to be the same in both commands.
- `ro` and `wo` say what the container can do: the display can only read the topic, and the sensor can only write to it.
- `every=1s` is the time between two values.
- If a board cannot download from a registry, [load the images from files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

## What you see

The sensor prints nothing. After some seconds, look at the output of the display:

```sh
ocre logs display
```

```
It is 20.0 degrees
It is 20.1 degrees
It is 20.2 degrees
It is 20.3 degrees
```

The first line can also be `There is no new temperature`, if more than three seconds pass before the sensor starts. This happens the first time, when Ocre has to download its image.

Now stop the sensor, wait some seconds, and look again:

```sh
ocre stop sensor
ocre logs display
```

The display goes on without the sensor. After three seconds without a value, there is a new line at the end:

```
It is 20.0 degrees
It is 20.1 degrees
It is 20.2 degrees
It is 20.3 degrees
There is no new temperature
```

At the end, stop the display, and remove both containers:

```sh
ocre stop display
ocre rm display
ocre rm sensor
```

## How it works

[`main.c`](main.c) waits for the timer, and then writes one value to `/dev/temperature`. Each write is one message, as text:

```c
/* There is no real sensor in this example: from 20.0 to 25.0, and again */
int tenths = 200 + count % 51;

if (dprintf(temperature, "%d.%d", tenths / 10, tenths % 10) < 0)
```

If nobody reads the topic, the value is lost, and this is not an error. So the sensor also runs without the display.

If the command gives no time, the timer does not run, and the first read is at the end of the file. Then `wait_for_tick()` starts the timer itself: it writes `every 1s` to the same file.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "temperature:/dev/temperature=topic,wo,about=Where to send the temperature"
        "tick:/dev/tick=timer,about=When to send it. Each second if it has no time"
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target temperature-sensor temperature-display
ocre load -t temperature-sensor build/images/temperature-sensor.tar
ocre load -t temperature-display build/images/temperature-display.tar
ocre run -d -n display -D /dev/temperature=messages,topic=temperature,ro temperature-display
ocre run -d -n sensor -D /dev/temperature=messages,topic=temperature,wo -D /dev/tick=timer,every=1s temperature-sensor
```

This is for Linux. [Here](../../README.md#on-a-board) is how the files get to a board.

Some ideas:

- **Several sensors:** this needs no build. Run the sensor again, with another name and another `topic`. The `subscriber` of [messaging](../messaging/README.md) shows all of them.
- **A real sensor on Linux:** many computers have the temperature of the processor in the file `/sys/class/thermal/thermal_zone0/temp`, in thousandths of a degree. Open and read `/dev/sensor` for each value, and calculate `tenths` from it. Add `"sensor:/dev/sensor=file,ro"` to `NEEDS`, and `-D /dev/sensor=bind,src=/sys/class/thermal/thermal_zone0/temp,ro` to the command.
- **A real sensor on a board:** Ocre has no driver for sensors yet. An application can have [its own driver](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/application/WritingDrivers.md).
