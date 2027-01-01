# blink

A program that blinks a LED.

It shows how a container uses a pin and a timer. The program does not know which LED it is, or how fast it blinks: the command that runs it decides this. So the same image works on every board, and on Linux. Without a LED, a normal file is enough to try it.

## What it needs

| Need | File | Why |
|------|------|-----|
| `led`, optional | `/dev/led`, with the driver [`gpio`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md) and its option `out` | The LED. The program writes `0` or `1` to `/dev/led/value` |
| `tick` | `/dev/tick`, with the driver [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | It says when the LED changes. Ocre [adds it by itself](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#automatic-mounts), and then the LED changes each second |

The LED is optional because there is another way: a file in `/dev/led/value`, with the driver [`bind`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/bind.md). One of the two must be there. Otherwise the container starts, but the program ends at once:

```
Warning: The image can also use 'led': /dev/led, pin,out
/dev/led/value: No such file or directory
```

It runs on Linux, NuttX and Zephyr. The image has 32 KB.

## Run it

### On a board

With NuttX and Zephyr, the command is the same. `led0` is the first LED of the board:

```sh
ocre run --rm -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 ghcr.io/project-ocre/samples/blink:edge
```

- `-D PATH=DRIVER,OPTIONS` puts a virtual file into the container. Here, `/dev/led` is the pin with the name `led0`, and `out` makes it an output.
- `every=500` is the time between two changes, in milliseconds. So the LED blinks once each second.
- `--rm` removes the container when it ends. Then another container can have the LED.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

| Board | The LED `led0` |
|-------|----------------|
| Pimoroni Pico Plus 2 W | The LED of the board. It is on a pin of the Wi-Fi chip, so the first start needs a moment longer on NuttX if the Wi-Fi was not on. The board does not need a network |
| ESP32-S3-DevKitC-1 | The LED with colors, which is a strip with one LED. The firmware of Ocre makes it look like a pin, on NuttX and on Zephyr. It is white, and not very bright |
| B-U585I-IOT02A, only with Zephyr | The green LED. The red one is `led1` |
| Simulators of NuttX and Zephyr | There is a pin `led0`, but nobody can see it. The output below shows that it works |

If the LED of the ESP32-S3-DevKitC-1 stays dark, you possibly have the version 1.0 of the board, where it is on another pin. The pages for [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/esp32s3_devkitc.md#led-and-button) and [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/esp32s3_devkitc.md#led) say how to build the firmware for it.

### On Linux

You do not need a LED for this. A normal file is enough:

```sh
echo 0 > /tmp/led
ocre run --rm -D /dev/led/value=bind,src=/tmp/led -D /dev/tick=timer,every=500 ghcr.io/project-ocre/samples/blink:edge
```

`src=/tmp/led` is the file of your computer. It has to exist before.

For a real LED, replace the first `-D`:

| LED | Option |
|-----|--------|
| One of the system, from the list in `/sys/class/leds` | `-D /dev/led/value=bind,src=/sys/class/leds/NAME/brightness`. The user of Ocre must be allowed to write to this file |
| On a pin, for example the pin 17 of a Raspberry Pi | `-D /dev/led=gpio,port=gpiochip0,pin=17,out`. [Here](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md#names-and-ports-on-linux) is how to find the names |

## What you see

The program prints the level each time that it changes the LED:

```
LED: 1
LED: 0
LED: 1
```

With a file in place of the LED, Ocre can print this line before. It is right, because you gave it no pin:

```
Warning: The image can also use 'led': /dev/led, pin,out
```

Ctrl-C stops the program. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background, with a name:

```sh
ocre run -d --rm -n blink -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 ghcr.io/project-ocre/samples/blink:edge
ocre logs blink
ocre stop blink
```

`-d` is for the background, and `-n blink` is the name for the other two commands. `ocre logs` shows the output until now.

| If this happens | The reason is |
|-----------------|---------------|
| `This board does not have a pin with the name 'led0'` | The firmware has no such name. Use [`port` and `pin`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md#options) |
| `There is no GPIO port 'gpiochip0'` | This computer has no pins, or the chip has another name |
| `A container already has ...`, and the pin | Each pin belongs to [one container](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md#one-container-for-each-pin), also while it is stopped. Remove the other one with `ocre rm` |

## How it works

[`main.c`](main.c) opens the two files. A read of `/dev/tick` waits until the timer expires, so there is no `sleep()`. Then the program writes the new level:

```c
for (count = 0; wait_for_tick(tick, count == 0); count++)
{
    const char *level = count % 2 ? "0" : "1";

    /* Always at the beginning, so that it also works with a usual file */
    if (pwrite(led, level, 1, 0) != 1)
```

If the command gives no time, the timer does not run, and the first read is at the end of the file. Then `wait_for_tick()` starts the timer itself: it writes `every 1s` to the same file.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. `pin` and `timer` are [protocols](../../README.md#needs), and not drivers, so whoever runs the image can choose the driver:

```cmake
    NEEDS
        "led:/dev/led=pin,out,optional,about=The LED. A file in /dev/led/value is also enough"
        "tick:/dev/tick=timer,about=When the LED changes. Each second if it has no time"
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target blink
ocre load -t blink build/images/blink.tar
echo 0 > /tmp/led
ocre run --rm -D /dev/led/value=bind,src=/tmp/led -D /dev/tick=timer,every=500 blink
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Faster or slower:** this needs no build. Use another time, such as `every=100` or `every=2s`.
- **A short flash:** change `count % 2` to `count % 10`. With `every=100`, the LED is then on for 0.1 seconds in each second.
- **A button for the LED:** the sample [button](../button/README.md) waits for a pin.
