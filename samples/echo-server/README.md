# echo-server

A TCP server on port 8000 that sends back everything that it gets.

It shows how a program that already uses sockets runs in a container: the code only has the usual functions, such as `socket()`, `bind()` and `accept()`, and nothing of Ocre. Use it as the start for your own server, or to test if clients can reach a device.

## What it needs

| Need | File | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) and its option `listen` | To be a server on port 8000 |

A container has no network until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  network   /net   network,listen   To be a server on port 8000
For example:
  ocre run -D /net=net ghcr.io/project-ocre/samples/echo-server:edge
```

The example of Ocre also allows connections to others. For this program, `net,listen` is enough.

It runs on Linux, NuttX and Zephyr. A board needs a network. The image has 41 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /net=net,listen ghcr.io/project-ocre/samples/echo-server:edge
```

- `-D /net=net,listen` gives the container the network, but only to be a server. It cannot connect to anything.
- With `listen=8000` instead of `listen`, it can only use this port.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

Then connect to it from another terminal, with the address of the device instead of `localhost`:

```sh
nc localhost 8000
```

| System | The address of the device |
|--------|---------------------------|
| Linux | `localhost`, or `ip address` |
| NuttX | `ifconfig` on a board. The simulator uses the network of your computer, so it is `localhost` |
| Zephyr | `net ipv4` on a board. The simulator has [two kinds of network](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/simulator.md#network). With the one of the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md#zephyr), it is `localhost`, and with the other one, `net ipv4` shows it |
| QEMU | `localhost`, but only if its port is forwarded: [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/qemu.md#network), [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/qemu.md#network) |

If Ocre runs in Docker, as in the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md), nobody outside can connect, unless you start the container of Docker with the option `-p 8000:8000`.

If you have no `nc`, `telnet localhost 8000` does the same.

## What you see

The server says hello. After that, each line that you type comes back:

```
Hi there, I am an echo server! Whatever you type I will echo back to you.
hello
hello
```

In the terminal of the container:

```
Echo server listening on port 8000
...
Client connected from 0.0.0.0:0
You said: 'hello'
```

The address is always `0.0.0.0:0`, because the library for sockets [does not know the one of a client](../../README.md#sockets).

Ctrl-C stops the server. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background. With `ocre run -d -n echo ...`, it runs in the background: `ocre logs echo` shows its output, and `ocre stop echo` stops it.

| If this happens | The reason is |
|-----------------|---------------|
| `bind: Address in use` | Another program or container of the device already uses port 8000 |
| A second client gets no answer | The server has one client at a time. The others wait until it leaves |

## How it works

[`main.c`](src/main.c) is a usual server: `socket()`, `bind()` and `listen()` once, and then `accept()` for each client. `handle_client()` sends back what `recv()` gets, until the client is gone.

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions. It opens files in `/net`: `/net/tcp-listen/8000` is the server, and each client is another file. So the image needs no function that only Ocre has.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
ocre_image(TARGET echo-server.wasm NAME ${OCRE_SAMPLES}/echo-server:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,listen,about=To be a server on port 8000"
)
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target echo-server
ocre load -t echo-server build/images/echo-server.tar
ocre run --rm -D /net=net,listen echo-server
```

Some ideas:

- **Another port:** change `PORT` in `main.c`, and the text and `--expose` in `CMakeLists.txt`.
- **Several clients at the same time:** use `poll()`, or a thread for each one. The [README](../../README.md#posix-timers) explains threads.
- **Without the library:** open `/net/tcp-listen/8000` and call `accept()` for it. [This page](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/tcp_server.md) has an example.
