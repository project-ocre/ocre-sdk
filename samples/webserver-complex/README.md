# webserver-complex

A web server on port 8000 with several pages, buttons, a WebSocket and a small API, with the library [Mongoose](https://github.com/cesanta/mongoose). [webserver](../webserver/README.md) is simpler.

It uses the library for [sockets](../../README.md#sockets), which needs this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/net` | [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) with `listen` | A directory with the network. The container can be a server, and nothing else |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target webserver-complex
ocre load -t webserver-complex build/images/webserver-complex.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board) with a network:

```sh
ocre run --rm -D /net=net,listen webserver-complex
```

Then open http://localhost:8000 in a browser. The API also works in another terminal:

```sh
curl http://localhost:8000/increment
curl http://localhost:8000/api/counter
```

```
{"counter": 1, "uptime": 5}
```

On a board, replace `localhost` with its address. `net iface` shows it on Zephyr, and `ifconfig` on NuttX. Ctrl-C stops the server.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
