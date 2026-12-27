# Ocre SDK and Sample Suite

The Ocre SDK has libraries and examples for containers of Ocre, which are programs in C that compile to WebAssembly.

A container does not need functions of Ocre. It uses the ones of its C library, and gets timers, pins, messages and connections as [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/vfs/README.md). The [libraries](#libraries) are for programs that were written for something else.

All examples are designed to be built using [wasi-sdk](https://github.com/WebAssembly/wasi-sdk) and executed inside the [Ocre Runtime](https://github.com/project-ocre/ocre-runtime), a lightweight WASI-compatible runtime tailored for embedded-style workloads.

## Repository Structure
```
  ├── ocre-sdk                  # Libraries: headers + sources
  ├── generic                   # Platform-independent examples
  │   ├── blinky, echo-server, filesystem, etc. 
  │   └── build folders per sample 
  ├── board_specific            # Hardware-targeted examples 
  │   ├── arduino_portenta_h7 
  │   └── b_u585i_iot02a
  ├── testing                   # Testing and potentially faulty images.
  │   └── return0, return1, pthread, etc. 
```

Each sample includes:
- CMakeLists.txt for build configuration
- A build/ directory (created during compilation)
- Optional subfolders like src/, fs/, or IMU/ depending on the sample

## Getting Started

### Clone the Repository

To get started with the full example suite:

```bash
git clone https://github.com/project-ocre/ocre-sdk.git
```

Or add the SDK as a submodule to your own project:

```bash
git submodule add https://github.com/project-ocre/ocre-sdk.git
```

## Building with wasi-sdk
All examples are designed to compile to .wasm using [wasi-sdk](https://github.com/WebAssembly/wasi-sdk).

CMake looks for it in this order:

1. `WASI_SDK_PATH`, given with `cmake -DWASI_SDK_PATH=/path/to/wasi-sdk ..` or as an environment variable
2. `/opt/wasi-sdk`, where the [devcontainers](https://github.com/project-ocre/ocre-runtime/blob/main/docs/Devcontainers.md) of Ocre have it
3. Otherwise, it downloads version 29, about 120 MB, to the directory `.wasi-sdk` of this repository, and checks it. This only happens once, on Linux and macOS, with an x86 or Arm processor of 64 bits.

### Build Instructions
Each sample can be built independently. Here's a generic flow

```bash
cd generic/blinky
mkdir -p build && cd build
cmake ..
cmake --build .
```
This will generate a .wasm binary in the build/ directory.

To build all of them, do the same in the root of the repository. The images are then in `build/dist`.

### Samples with a network

`echo-server`, `log_mirror_forwarder`, `modbus-client`, `modbus-server`, `webserver` and `webserver-complex` need two files with the functions for the network, such as `socket()`. They belong to the runtime engine of Ocre, and must be from the same version. So they are not in this repository.

The archive of a release has them in `ocre-sdk/lib-socket`. In a clone of the repository, give the absolute path of the runtime engine, which is a submodule of [ocre-runtime](https://github.com/project-ocre/ocre-runtime):

```bash
cmake -DWAMR_ROOT=/path/to/ocre-runtime/wasm-micro-runtime ..
```

`WAMR_ROOT` can also be an environment variable. Without these files, everything else is built, and CMake says why these samples are not.

Repeat the same process for any other sample—whether under generic/ or board_specific/

## Running with Ocre Runtime
All compiled .wasm samples are compatible with the [Ocre Runtime](https://github.com/project-ocre/ocre-runtime), which provides a lightweight execution environment for WASI modules.

Example:
```bash
ocre run hello-world.wasm
```

The image has to be in the directory `images` of the [working directory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/StateInformation.md) of Ocre.

## Example Categories
### Generic Samples
- [virtual-files](generic/virtual-files/README.md): blink, button, temperature-sensor, temperature-display. Start here: they show how a container uses timers, pins and messages with only its C library
- blinky
- hello-world
- echo-server
- filesystem, filesystem-full, shared-filesystem
- webserver
- messaging: publisher, subscriber, multipublisher-subscriber
- modbus-client
### Board-Specific Samples
- arduino_portenta_h7: blinky-h7
- b_u585i_iot02a: modbus-server, blinky-xmas, blinky-u585, blinky-button

## Libraries

### timerfd

WASI does not have the `timerfd` of Linux. The library `ocre_timerfd` adds it, with the header `sys/timerfd.h`, so programs that use it do not have to change:

```cmake
target_link_libraries(my-image.wasm
    PRIVATE
    ocre_timerfd
)
```

It uses the [driver `timerfd`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/vfs/drivers/timerfd.md) of Ocre. Without this virtual file, `timerfd_create()` fails with `ENODEV`:

```sh
ocre run -D /dev/timerfd=timerfd my-image.wasm
```

`timerfd_create()`, `timerfd_settime()` and `timerfd_gettime()` work as in Linux. Only `TFD_TIMER_CANCEL_ON_SET` is not supported, and the only clocks are `CLOCK_REALTIME` and `CLOCK_MONOTONIC`.

### POSIX timers

WASI does not have `timer_create()` either. The library `ocre_timer` adds it, with `timer_settime()`, `timer_gettime()`, `timer_getoverrun()` and `timer_delete()`. The program includes `time.h` and `signal.h`, as on other systems. The functions of the timers are called by a thread, so set `OCRE_THREADS` before `ocre.cmake` is included:

```cmake
set(OCRE_THREADS TRUE)
include(/path/to/ocre-sdk/ocre.cmake)
```

```cmake
target_link_libraries(my-image.wasm
    PRIVATE
    ocre_timer
)
```

```c
#include <signal.h>
#include <time.h>

static void tick(union sigval value)
{
    /* Each second, in another thread */
}

...

timer_t timer;
struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = tick};
const struct itimerspec times = {.it_value = {.tv_sec = 1}, .it_interval = {.tv_sec = 1}};

timer_create(CLOCK_MONOTONIC, &event, &timer);
timer_settime(timer, 0, &times, NULL);
```

It is on top of `timerfd`, so the container needs the same virtual file:

```sh
ocre run -D /dev/timerfd=timerfd my-image.wasm
```

This is different from other systems:

- There is no `SIGEV_SIGNAL`, because WASI has no signals that interrupt a program. `timer_create()` fails with `ENOTSUP`, also with `NULL` instead of the `struct sigevent`, which means the same. `alarm()` and `setitimer()` do not exist.
- One thread calls the functions of all the timers, one after the other. If a function is slow, the others wait, and `timer_getoverrun()` tells how many times were missed. It is one of the [threads](https://github.com/project-ocre/ocre-runtime/blob/main/docs/WritingContainers.md) that a container can have. `sigev_notify_attributes` is ignored.
- Without `OCRE_THREADS`, only `SIGEV_NONE` works: the program asks with `timer_gettime()` how much time is left.
- There can be 32 timers. The only clocks are `CLOCK_REALTIME` and `CLOCK_MONOTONIC`.

If the program can wait with `poll()` or `read()`, `timerfd` is simpler, and needs no thread.

### ocre_api

Older versions of Ocre had the capability `ocre:api`, with functions such as `ocre_timer_create()`. The library `ocre_api` has the same functions and the same header `ocre_api.h`, but it is a part of the container, and uses virtual files. So an old program only has to be compiled again. For a new program, use the virtual files instead: [this page](https://github.com/project-ocre/ocre-runtime/blob/main/docs/vfs/FromOcreApi.md) has a replacement for each function.

Instead of `-k ocre:api`, give the container the virtual files that it needs. They are always in the same places:

| The program uses | Options |
|------------------|---------|
| Timers | `-D /dev/timerfd=timerfd` |
| Messages | `-D /dev/bus=messages`, and with `,ro` if it only subscribes |
| Only publishes one topic, such as `test/topic` | `-D /dev/bus/test.topic=messages,topic=test.topic,wo` |
| A pin that is an output, with its port and number | `-D /dev/gpio/PORT/PIN=gpio,port=LABEL,pin=PIN,out` |
| A pin that is an input | `-D /dev/gpio/PORT/PIN=gpio,port=LABEL,pin=PIN,pull=up` |
| Changes of this input | The same, with `,edge=both` at the end |
| A pin with a name, such as `led0` | `-D /dev/gpio/led0=gpio,name=led0,out`, or `-D /dev/gpio/sw0=gpio,name=sw0,edge=both` for an input |

`LABEL` is the name of the port in the devicetree. `PORT` is the number that the program uses for it. On the B-U585I-IOT02A, 0 is `gpioa`, 1 is `gpiob`, and so on. For example, `blinky-u585` needs:

```sh
ocre run -D /dev/timerfd=timerfd -D /dev/gpio/7/7=gpio,port=gpioh,pin=7,out blinky-u585.wasm
```

And `blinky-button`, which also waits for the button:

```sh
ocre run -D /dev/gpio/7/7=gpio,port=gpioh,pin=7,out -D /dev/gpio/2/13=gpio,port=gpioc,pin=13,pull=up,edge=both blinky-button.wasm
```

This needs a version of Ocre where each pin is a [directory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/vfs/drivers/gpio.md) with the files `value` and `edge`.

If a file is missing, the library writes its path to the standard error.

This is different from before:

- There are no sensors, because there is no driver for them yet. The compiler says so.
- `1` means high for a pin that is given by `port` and `pin`. With `name`, it means on, as for all the virtual files. For an old program that turns on the LED with `0`, use `port` and `pin` also for `/dev/gpio/led0`.
- An event of a pin that was configured by its name does not say which one it is.
- To publish a message is not an error if nobody has subscribed.
- The names of the topics have other [rules](https://github.com/project-ocre/ocre-runtime/blob/main/docs/vfs/drivers/messages.md#options). So the library writes a `/` as `.`, and other characters that are not allowed, such as capital letters, as `_` and two hexadecimal digits. The result has at most 64 characters.
- The first line of a message is the content type. A program that does not use this library has to do the same. Together, they have at most 1024 bytes.
- `uname()` is the one of the C library, and knows nothing about the board.

## Contributing
Want to add a new board or example? Fork the repo, create your sample under generic/ or board_specific/, and submit a pull request. Contributions are welcome
