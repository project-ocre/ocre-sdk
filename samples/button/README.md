# button

Counts how many times a button was pressed. There are no callbacks: the program waits until something happens.

It uses this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/dev/button/edge` | [`gpio`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md) with `edge=rising` | Each read waits until the button is pressed |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target button
ocre load -t button build/images/button.tar
```

## Run it on a board

[Bring the image to the board](../../README.md#on-a-board). `sw0` is the first button of the board:

```sh
ocre run --rm -D /dev/button=gpio,name=sw0,edge=rising button
```

Each time that you press the button, it prints a line:

```
Pressed: 1
Pressed: 2
```

Without a board, use the [simulator of NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/simulator.md). There, the button is pressed while the LED `led0` is on. So start this container in the background, then [blink](../blink/README.md) for some seconds, and look at the output:

```sh
ocre run -d -n button -D /dev/button=gpio,name=sw0,edge=rising button
ocre run --rm -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 blink
ocre logs button
```

Use `edge=rising`. With `edge=both`, the program also counts each time that the button is released.

## Run it on Linux

This needs a computer with pins, such as a Raspberry Pi. For example, with a button between the pin 27 and the ground:

```sh
ocre run --rm -D /dev/button=gpio,port=gpiochip0,pin=27,low,pull=up,edge=rising button
```

`low` means that the button is pressed when the pin is low, and `pull=up` enables the resistor that the button needs.
