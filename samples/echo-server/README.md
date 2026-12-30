# echo-server

A TCP server on port 8000 that sends back everything that it gets. It uses the normal functions for sockets, such as `socket()` and `accept()`, and has one client at a time.

It uses the library for [sockets](../../README.md#sockets), which needs this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/net` | [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) with `listen` | A directory with the network. The container can be a server, and nothing else |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target echo-server
ocre load -t echo-server build/images/echo-server.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board) with a network:

```sh
ocre run --rm -D /net=net,listen echo-server
```

Then connect to it in another terminal, with `telnet` or `nc`, and type something:

```sh
nc localhost 8000
```

```
Hi there, I am an echo server! Whatever you type I will echo back to you.
hello
hello
```

The server prints what it gets:

```
You said: 'hello'
```

On a board, replace `localhost` with its address. `net iface` shows it on Zephyr, and `ifconfig` on NuttX. Ctrl-C stops the server.
