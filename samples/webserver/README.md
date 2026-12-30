# webserver

A small web server on port 8000, with the library [Mongoose](https://github.com/cesanta/mongoose). It has one page, which counts how many times it was opened.

It uses the library for [sockets](../../README.md#sockets), which needs this [virtual file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| File | Driver | What it is |
|------|--------|------------|
| `/net` | [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) with `listen` | A directory with the network. The container can be a server, and nothing else |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target webserver
ocre load -t webserver build/images/webserver.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board) with a network:

```sh
ocre run --rm -D /net=net,listen webserver
```

Then open http://localhost:8000 in a browser, or use another terminal:

```sh
curl http://localhost:8000
```

```
<!DOCTYPE html><html><head><title>WASM Webserver Demo</title></head><body><h1>Hello, World!</h1>Refresh counter: 0</body></html>
```

On a board, replace `localhost` with its address. `net iface` shows it on Zephyr, and `ifconfig` on NuttX. Ctrl-C stops the server.
