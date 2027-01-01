# modbus-client

A device for the protocol Modbus TCP, on port 1502, with 64 holding registers. In spite of its name, this sample is the server.

It shows how a container can speak a protocol of the industry, which other machines already know. A Modbus client can read the registers (function 3), and change one of them (function 6). They are only numbers in the memory of the program. Use it to test a Modbus client, or as the start for a device with real values. It uses the library [Mongoose](https://github.com/cesanta/mongoose) for the connections.

## What it needs

| Need | File | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) and its option `listen` | To be a server on port 1502 |

A container has no network until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  network   /net   network,listen   To be a server on port 1502
For example:
  ocre run -D /net=net ghcr.io/project-ocre/samples/modbus-client:edge
```

The example of Ocre also allows connections to others. For this program, `net,listen` is enough.

It runs on Linux, NuttX and Zephyr. A board needs a network. The image has 76 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /net=net,listen ghcr.io/project-ocre/samples/modbus-client:edge
```

- `-D /net=net,listen` gives the container the network, but only to be a server. It cannot connect to anything. With `listen=1502` instead of `listen`, it can only use this port.
- `--rm` removes the container when it ends.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

Then connect to it with any Modbus client. For example, `mbpoll` writes 123 to the first register, and reads it again. Replace `localhost` with the address of the device:

```sh
mbpoll -m tcp -p 1502 -a 1 -r 1 -t 4 localhost 123
mbpoll -m tcp -p 1502 -a 1 -r 1 -t 4 -1 localhost
```

| System | The address of the device |
|--------|---------------------------|
| Linux | `localhost`, or `ip address` |
| NuttX | `ifconfig` on a board. The simulator uses the network of your computer, so it is `localhost` |
| Zephyr | `net ipv4` on a board. The simulator has [two kinds of network](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/simulator.md#network). With the one of the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md#zephyr), it is `localhost`, and with the other one, `net ipv4` shows it |
| QEMU | `localhost`, but only if its port is forwarded: [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/qemu.md#network), [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/qemu.md#network) |

If Ocre runs in Docker, as in the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md), nobody outside can connect, unless you start the container of Docker with the option `-p 1502:1502`.

## What you see

The second command shows the value of the register:

```
[1]: 	123
```

In the terminal of the container, there is only this line:

```
Modbus Listening on tcp://0.0.0.0:1502
```

All the registers are 0 at the start, and again after each restart of the container.

Ctrl-C stops the server. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background, with `ocre run -d -n modbus ...`. Then `ocre logs modbus` shows its output, and `ocre stop modbus` stops it.

| If this happens | The reason is |
|-----------------|---------------|
| `Failed to listen on tcp://0.0.0.0:1502` | Another program or container of the device already uses port 1502 |
| The client says `Illegal data address` | There are only 64 registers |
| The client says `Illegal function` | The program only knows the functions 3 and 6 |

## How it works

[`main.c`](main.c) starts the server with `mg_listen()`, and then calls `mg_mgr_poll()` again and again. Mongoose collects what arrives. `handle_received()` waits until a request is complete, because TCP has no messages: a request can arrive in several parts. Then `handle_modbus()` answers it:

```c
holding_registers[reg] = value;
mg_send(c, buf, len); // Echo original request
```

The usual port of Modbus is 502. This program uses 1502, because on Linux, a normal user cannot use the ports below 1024.

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions, on top of the files in `/net`.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "network:/net=network,listen,about=To be a server on port 1502"
```

The same file gives the program a memory of 64 KB, which is the smallest size. [Memory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#memory) explains the options.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target modbus-client
ocre load -t modbus-client build/images/modbus-client.tar
ocre run --rm -D /net=net,listen modbus-client
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Real values:** write them to `holding_registers` before `mg_mgr_poll()`, for example from a topic, as in [temperature-display](../temperature-display/README.md).
- **Another port:** change `MODBUS_TCP_PORT` in `main.c`, and the text and `--expose` in `CMakeLists.txt`.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
