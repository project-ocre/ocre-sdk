# modbus-server

A device for the protocol Modbus TCP, on port 1502, with 64 holding registers.

It shows how a container can speak a protocol of the industry, which other machines already know. A Modbus client can read the registers (function 3), and change one of them (function 6). They are only numbers in the memory of the program. Use it to test a Modbus client, or as the start for a device with real values. It also shows a server with several clients at the same time, in one thread and with a fixed amount of memory.

## What it needs

| Need | File | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) and its option `listen` | To be a server on port 1502 |

A container has no network until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  network   /net   network,listen   To be a server on port 1502
For example:
  ocre run -D /net=net ghcr.io/project-ocre/samples/modbus-server:edge
```

The example of Ocre also allows connections to others. For this program, `net,listen` is enough.

It runs on Linux, NuttX and Zephyr. A board needs a network. The image has 39 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /net=net,listen ghcr.io/project-ocre/samples/modbus-server:edge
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
| `Failed to listen on tcp://0.0.0.0:1502: Address in use` | Another program or container of the device already uses port 1502 |
| `accept: No file descriptors available` | The device has no more connections. On NuttX and Zephyr, this is usually the fifth client. It waits until another one leaves |
| The server closes a new connection at once | It already has 19 clients |
| The client says `Illegal data address` | There are only 64 registers |
| The client says `Illegal function` | The program only knows the functions 3 and 6 |

## How it works

[`main.c`](main.c) starts the server with `socket()`, `bind()` and `listen()`. Then one loop does everything: `poll()` waits until something happens, for the server and for all the clients together.

Each client has a place in the array `clients`, with one buffer for its request and one for its answer. So the program never needs more memory, whatever the clients do:

- **A request is not complete:** TCP has no messages, so a request can arrive in several parts, and several requests can arrive together. `handle_client()` collects the parts, and only calls `handle_modbus()` for a complete request.
- **A client does not read its answers:** then `send()` only takes a part of an answer, or nothing. The program keeps the rest, and waits with `POLLOUT` until it can send more. In the meantime, it does not read new requests of this client. The others do not notice it.
- **Somebody sends something else than Modbus:** the connection is closed.
- **There are too many clients:** number 20 is closed at once. But a small device has fewer connections, and there `accept()` fails before. The client continues to wait then, and `poll()` would report it again and again. So the program does not look at the server for one second, or until something else happens.

`handle_modbus()` has the two functions of Modbus. This is how it changes a register:

```c
holding_registers[reg] = value;
set_answer(c, buf, len); // Echo original request
```

The usual port of Modbus is 502. This program uses 1502, because on Linux, a normal user cannot use the ports below 1024.

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions, on top of the files in `/net`.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "network:/net=network,listen,about=To be a server on port 1502"
```

The same file gives the program a memory of 64 KB, which is the smallest size. 8 KB of it are the stack. With 19 clients, the program needs 3 KB of stack, and 13 KB for everything else. [Memory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#memory) explains the options.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target modbus-server
ocre load -t modbus-server build/images/modbus-server.tar
ocre run --rm -D /net=net,listen modbus-server
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Real values:** open a file that has them, for example a topic, as in [temperature-display](../temperature-display/README.md). Add it to the files of `poll()`, and write what you read to `holding_registers`.
- **Clients that do nothing:** a client can keep its connection without using it, and then nobody else can have it. Remember the time of the last request of each client, give `poll()` a time limit, and close the connection of a client that is silent for too long.
- **Another port:** change `MODBUS_TCP_PORT` in `main.c`, and the text and `--expose` in `CMakeLists.txt`.
