# blink

Blinks a LED. The program does not know which LED it is, or how fast it blinks: the command that runs it decides this. So the same image works on every board, and on Linux.

It uses these [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/dev/led/value` | [`gpio`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md), or [`bind`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/bind.md) on Linux | The program writes `0` or `1` |
| `/dev/tick` | [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | A line each time that the LED has to change. Without a time, the program chooses one second |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target blink
ocre load -t blink build/images/blink.tar
```

## Run it on Linux

You do not need a LED for this. A normal file is enough:

```sh
echo 0 > /tmp/led
ocre run --rm -D /dev/led/value=bind,src=/tmp/led -D /dev/tick=timer,every=500 blink
```

Ocre warns that the image can also use a LED in `/dev/led`. This is right, because here it is a file. Then the program prints the level each time, until you press Ctrl-C:

```
LED: 1
LED: 0
LED: 1
```

For a real LED, replace the first option:

| LED | Option |
|-----|--------|
| One of the system, from the list in `/sys/class/leds` | `-D /dev/led/value=bind,src=/sys/class/leds/NAME/brightness` |
| On a pin, for example the pin 17 of a Raspberry Pi | `-D /dev/led=gpio,port=gpiochip0,pin=17,out` |

## Run it on a board

[Bring the image to the board](../../README.md#on-a-board). `led0` is the first LED of the board:

```sh
ocre run --rm -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 blink
```

The LED blinks once each second, and the output is the same as on Linux.
