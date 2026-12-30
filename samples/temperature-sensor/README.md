# temperature-sensor

Sends a temperature to a topic. It does not know who gets it, or if there is anybody. [temperature-display](../temperature-display/README.md) shows it. The two containers do not know each other, and do not need a network.

There is no real sensor: the values begin with 20.0, and are 0.1 higher each time.

It uses these [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/dev/tick` | [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | A line each time that there is a new value. Without a time, the program chooses one second |
| `/dev/temperature` | [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) | Each write is one message |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target temperature-sensor temperature-display
ocre load -t temperature-sensor build/images/temperature-sensor.tar
ocre load -t temperature-display build/images/temperature-display.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board). The display starts first. With `ro`, it can only read the topic, and with `wo`, the sensor can only write to it:

```sh
ocre run -d -n display -D /dev/temperature=messages,topic=temperature,ro temperature-display
ocre run -d -n sensor -D /dev/temperature=messages,topic=temperature,wo -D /dev/tick=timer,every=1s temperature-sensor
```

After some seconds, look at the output of the display:

```sh
ocre logs display
```

```
It is 20.0 degrees
It is 20.1 degrees
It is 20.2 degrees
```

Then stop the sensor, wait some seconds, and look again:

```sh
ocre kill sensor
ocre logs display
```

After three seconds without a message, the display says:

```
There is no new temperature
```

To remove both containers:

```sh
ocre kill display
ocre rm display
ocre rm sensor
```
