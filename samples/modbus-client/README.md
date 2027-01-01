# modbus-client

A device for the protocol Modbus TCP, on port 1502, with 64 simulated holding registers. A Modbus client can read them (function 3), and change one of them (function 6). In spite of its name, this sample is the server. It uses the library [Mongoose](https://github.com/cesanta/mongoose).

It uses the library for [sockets](../../README.md#sockets), which needs this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/net` | [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) with `listen` | A directory with the network. The container can be a server, and nothing else |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target modbus-client
ocre load -t modbus-client build/images/modbus-client.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board) with a network:

```sh
ocre run --rm -D /net=net,listen modbus-client
```

```
Modbus Listening on tcp://0.0.0.0:1502
```

Then connect to it with any Modbus client. For example, `mbpoll` writes 123 to the first register, and reads it again:

```sh
mbpoll -m tcp -p 1502 -a 1 -r 1 -t 4 localhost 123
mbpoll -m tcp -p 1502 -a 1 -r 1 -t 4 -1 localhost
```

```
[1]: 	123
```

On a board, replace `localhost` with its address. `net iface` shows it on Zephyr, and `ifconfig` on NuttX. Ctrl-C stops the server.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
