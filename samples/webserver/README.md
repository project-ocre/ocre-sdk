# webserver

A small web server on port 8000, with one page. The page counts how many times it was opened.

It shows how a program with a large library runs in a container. The library is [Mongoose](https://github.com/cesanta/mongoose), which was written for other systems, and uses the usual functions for sockets. Use it to test if a browser can reach a device, or to see how such a library is compiled. [webserver-complex](../webserver-complex/README.md) has more pages.

## What it needs

| Need | File | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) and its option `listen` | To be a server on port 8000 |

A container has no network until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  network   /net   network,listen   To be a server on port 8000
For example:
  ocre run -D /net=net ghcr.io/project-ocre/samples/webserver:edge
```

The example of Ocre also allows connections to others. For this program, `net,listen` is enough.

It runs on Linux, NuttX and Zephyr. A board needs a network. The image has 85 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /net=net,listen ghcr.io/project-ocre/samples/webserver:edge
```

- `-D /net=net,listen` gives the container the network, but only to be a server. It cannot connect to anything. With `listen=8000` instead of `listen`, it can only use this port.
- `--rm` removes the container when it ends.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

Then open http://localhost:8000 in a browser, or use another terminal. Replace `localhost` with the address of the device:

```sh
curl http://localhost:8000
```

| System | The address of the device |
|--------|---------------------------|
| Linux | `localhost`, or `ip address` |
| NuttX | `ifconfig` on a board. The simulator uses the network of your computer, so it is `localhost` |
| Zephyr | `net ipv4` on a board. The simulator has [two kinds of network](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/simulator.md#network). With the one of the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md#zephyr), it is `localhost`, and with the other one, `net ipv4` shows it |
| QEMU | `localhost`, but only if its port is forwarded: [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/qemu.md#network), [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/qemu.md#network) |

If Ocre runs in Docker, as in the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md), nobody outside can connect, unless you start the container of Docker with the option `-p 8000:8000`.

## What you see

The browser shows "Hello, World!" and the counter, which is higher each time that you open the page again. With `curl`:

```
<!DOCTYPE html><html><head><title>WASM Webserver Demo</title></head><body><h1>Hello, World!</h1>Refresh counter: 0</body></html>
```

In the terminal of the container:

```
Web server listening on port: 8000
```

Ctrl-C stops the server. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background, with `ocre run -d -n web ...`. Then `ocre logs web` shows its output, and `ocre stop web` stops it.

| If this happens | The reason is |
|-----------------|---------------|
| `Failed to listen on http://0.0.0.0:8000` | Another program or container of the device already uses port 8000 |

## How it works

[`main.c`](main.c) starts the server with `mg_http_listen()`, and then calls `mg_mgr_poll()` again and again. Mongoose calls the function `fn()` for each request, which writes the page:

```c
if (mg_match(hm->uri, mg_str("/"), NULL) || mg_match(hm->uri, mg_str("/index.html"), NULL)) {
```

The counter is a variable, so it begins with 0 each time that the container starts.

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions, on top of the files in `/net`. [`mongoose_config.h`](mongoose_config.h) tells Mongoose which functions there are.

[`CMakeLists.txt`](CMakeLists.txt) says what the image needs. This is why Ocre can check it before the program runs:

```cmake
    NEEDS
        "network:/net=network,listen,about=To be a server on port 8000"
```

The same file gives the program a memory of 64 KB, which is the smallest size. [Memory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#memory) explains the options.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target webserver
ocre load -t webserver build/images/webserver.tar
ocre run --rm -D /net=net,listen webserver
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Another page:** change the text in `mg_http_printf_chunk()`, or add another `mg_match()` with its own path.
- **Another port:** change `HTTP_PORT` in `main.c`, and the text and `--expose` in `CMakeLists.txt`.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
