# webserver-complex

A web server on port 8000 with several pages, buttons, a WebSocket and a small API.

It shows how a container can be the user interface of a device: pages for a browser, and an API for other programs. Use it as the start for a page with settings or values. It uses the library [Mongoose](https://github.com/cesanta/mongoose). [webserver](../webserver/README.md) is simpler.

## What it needs

| Need | File | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) and its option `listen` | To be a server on port 8000 |

A container has no network until you give it one. So without this file, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  network   /net   network,listen   To be a server on port 8000
For example:
  ocre run -D /net=net ghcr.io/project-ocre/samples/webserver-complex:edge
```

The example of Ocre also allows connections to others. For this program, `net,listen` is enough.

It runs on Linux, NuttX and Zephyr. A board needs a network. The image has 97 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -D /net=net,listen ghcr.io/project-ocre/samples/webserver-complex:edge
```

- `-D /net=net,listen` gives the container the network, but only to be a server. It cannot connect to anything. With `listen=8000` instead of `listen`, it can only use this port.
- `--rm` removes the container when it ends.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

Then open http://localhost:8000 in a browser. Replace `localhost` with the address of the device:

| System | The address of the device |
|--------|---------------------------|
| Linux | `localhost`, or `ip address` |
| NuttX | `ifconfig` on a board. The simulator uses the network of your computer, so it is `localhost` |
| Zephyr | `net ipv4` on a board. The simulator has [two kinds of network](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/simulator.md#network). With the one of the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md#zephyr), it is `localhost`, and with the other one, `net ipv4` shows it |
| QEMU | `localhost`, but only if its port is forwarded: [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/qemu.md#network), [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/qemu.md#network) |

If Ocre runs in Docker, as in the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md), nobody outside can connect, unless you start the container of Docker with the option `-p 8000:8000`.

## What you see

| Path | What it does |
|------|--------------|
| `/` | The main page, with the counter and the buttons |
| `/status` | How long the program runs, and the counter |
| `/websocket` | A page that sends a text over a WebSocket, and shows the answer, which is the same text |
| `/increment`, `/reset` | Change the counter, and lead back to the main page. The buttons use them |
| `/api/counter` | The counter as JSON, for other programs |

The API also works in another terminal:

```sh
curl http://localhost:8000/increment
curl http://localhost:8000/api/counter
```

```
{"counter": 1, "uptime": 5}
```

`uptime` is the time since the start of the program, in seconds.

In the terminal of the container, there is a list of the addresses. `<IP>` is the address of the device. On a board that does not know the date, the line `Started` has a wrong one, such as 1970.

Ctrl-C stops the server. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background, with `ocre run -d -n web ...`. Then `ocre logs web` shows its output, and `ocre stop web` stops it.

| If this happens | The reason is |
|-----------------|---------------|
| `Failed to listen on http://0.0.0.0:8000` | Another program or container of the device already uses port 8000 |

## How it works

[`main.c`](main.c) starts the server with `mg_http_listen()`, and then calls `mg_mgr_poll()` again and again. Mongoose calls the function `fn()` for each request. It compares the path, and writes the page or the answer:

```c
} else if (mg_match(hm->uri, mg_str("/ws"), NULL)) {
  // Simple WebSocket upgrade for embedded
  mg_ws_upgrade(c, hm, NULL);
```

After this, the connection is a WebSocket, and `fn()` gets each message with `MG_EV_WS_MSG`.

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions, on top of the files in `/net`.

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
cmake --build build --target webserver-complex
ocre load -t webserver-complex build/images/webserver-complex.tar
ocre run --rm -D /net=net,listen webserver-complex
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Larger pages:** remove the line `#define EMBEDDED_MODE` in `main.c`. Then the pages have more colors and buttons, the main page shows the new time by itself, and there is also `/api/status`. The addresses `/increment` and `/reset` are gone: the buttons send a `POST` to `/api/counter`, and each visit of the main page also adds 1. The image has 102 KB.
- **Another port:** change `HTTP_PORT` in `main.c`, and the text and `--expose` in `CMakeLists.txt`.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
