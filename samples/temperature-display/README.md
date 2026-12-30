# temperature-display

Shows the temperatures that [temperature-sensor](../temperature-sensor/README.md) sends, and says when there are no new ones. It waits for a message with `poll()`, which can also have a timeout, and wait for several files.

It uses this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/dev/temperature` | [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) | Each read is one message |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target temperature-display
ocre load -t temperature-display build/images/temperature-display.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board):

```sh
ocre run --rm -D /dev/temperature=messages,topic=temperature,ro temperature-display
```

Without a sensor, it prints this every three seconds, until you press Ctrl-C:

```
There is no new temperature
```

The page of [temperature-sensor](../temperature-sensor/README.md#run) runs both together.
