# Samples for virtual files

These programs only use the C library. What they need are [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md), and the command that creates the container says what is behind each one. So the same image works on every board, and on Linux.

## blink

On a board, with the name that it has for its first LED, twice each second. The pin is a directory, and the program writes to `/dev/led/value`:

```sh
ocre run -D /dev/led=gpio,name=led0,out -D /dev/tick=timer,every=500 blink.wasm
```

On Linux, only this file is needed. It can be a LED of the system, for example with `src=/sys/class/leds/NAME/brightness`, or a usual file:

```sh
echo 0 > /tmp/led
ocre run -D /dev/led/value=bind,src=/tmp/led -D /dev/tick=timer,every=500 blink.wasm
```

## button

Only on a board. The program waits for the changes of `/dev/button/edge`:

```sh
ocre run -D /dev/button=gpio,name=sw0,edge=rising button.wasm
```

## temperature-sensor and temperature-display

Two containers, which only share a topic. One can only write to it, and the other one can only read it:

```sh
ocre run -d -n display -D /dev/temperature=messages,topic=temperature,ro temperature-display.wasm
ocre run -d -n sensor -D /dev/temperature=messages,topic=temperature,wo -D /dev/tick=timer,every=1s temperature-sensor.wasm
ocre logs display
```

After `ocre kill sensor`, the display says that there is no new temperature.
