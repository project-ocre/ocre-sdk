# log_mirror_forwarder

Shows a log file in a web page on port 8000. New lines appear there at once. It can also send them to an MQTT server.

It shows a complete program in a container: it reads a file of the device, has a web page in its image, and uses the network in both directions. Use it to look at the log of a device in a browser, or to collect the logs of several devices. It uses the library [Mongoose](https://github.com/cesanta/mongoose).

## What it needs

| Need | Path | Why |
|------|------|-----|
| `network`, required | `/net`, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) | It is a server for the web page, and connects to the MQTT server |
| `log`, required | `/log`, and `ro` is enough | The directory with the log. The name of the file has to be `syslog` |

Without them, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  log       /log   directory,ro             The directory with the file syslog
  network   /net   network,connect,listen   For the web page on port 8000 and for the MQTT server
For example:
  ocre run -v VOLUME:/log:ro -D /net=net ghcr.io/project-ocre/samples/log_mirror_forwarder:edge
```

The web page is in `/web`, which is a part of the image. So you do not have to give it.

It runs on Linux, NuttX and Zephyr. It was tested on Linux, in both simulators, and on an ESP32-S3 with NuttX and Zephyr. It needs more memory than the other samples, because it keeps the last 200 lines, and uses a WebSocket for each browser. The image has 126 KB.

## Run it

First make a directory with a log:

| System | Commands | Option |
|--------|----------|--------|
| Linux | `mkdir -p /tmp/log`, and `echo "The first line" > /tmp/log/syslog` | `-v /tmp/log:/log:ro` |
| NuttX | `mkdir /data/log`, and `echo "The first line" > /data/log/syslog` | `-v /data/log:/log:ro` |
| Zephyr | `fs mkdir /lfs/log`, and `fs write /lfs/log/syslog 48 69 0a`, which are the bytes of "Hi" | `-v /lfs/log:/log:ro` |

Then run the container. This is for Linux. For the others, use the option of the table:

```sh
ocre run --rm -D /net=net -v /tmp/log:/log:ro ghcr.io/project-ocre/samples/log_mirror_forwarder:edge
```

- `-D /net=net` gives the container the network.
- `-v /tmp/log:/log:ro` puts the directory in `/log`. With `ro`, the container can only read it.
- `--rm` removes the container when it ends.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

Open http://localhost:8000 in a browser. Replace `localhost` with the address of the device:

| System | The address of the device |
|--------|---------------------------|
| Linux | `localhost`, or `ip address` |
| NuttX | `ifconfig` on a board. The simulator uses the network of your computer, so it is `localhost` |
| Zephyr | `net ipv4` on a board. The simulator has [two kinds of network](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/simulator.md#network). With the one of the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md#zephyr), it is `localhost`, and with the other one, `net ipv4` shows it |
| QEMU | `localhost`, but only if its port is forwarded: [NuttX](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/nuttx/qemu.md#network), [Zephyr](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/boards/zephyr/qemu.md#network) |

If Ocre runs in Docker, as in the [Quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md), nobody outside can connect, unless you start the container of Docker with the option `-p 8000:8000`.

On a computer with systemd, this adds the real log to the same file, also while the program runs:

```sh
sudo journalctl -f -o short-iso >> /tmp/log/syslog
```

### Send the lines to an MQTT server

These steps are for Linux, or for a simulator that uses the network of your computer:

1. Install [Mosquitto](https://mosquitto.org), for example with `sudo apt install mosquitto mosquitto-clients`.
2. Add this to `/etc/mosquitto/mosquitto.conf`. It has no password, so it only accepts programs of the same computer:

   ```
   listener 1883 127.0.0.1
   allow_anonymous true
   ```

3. Restart it with `sudo service mosquitto restart`.
4. In the web page, enter the address `127.0.0.1` and the port `1883`, and press "Connect". Except for `localhost`, a name does not work, because Mongoose looks it up with UDP, which the library for sockets does not have.
5. Look at the messages:

   ```sh
   mosquitto_sub -t "demo/syslog/lines"
   ```

For a board, write the address of your computer in place of `127.0.0.1`, in the file and in the web page. Step 5 needs it too:

```sh
mosquitto_sub -h ADDRESS -t "demo/syslog/lines"
```

Then everybody in your network can use this server, so remove the two lines again afterwards, and restart Mosquitto.

## What you see

Add a line to the log in another terminal, and it appears in the page. A device often has only one terminal. There, run the container in the background, with `-d -n log` in place of `--rm`:

| System | Command that adds a line |
|--------|--------------------------|
| Linux | `echo "A new line" >> /tmp/log/syslog` |
| NuttX | `echo "A new line" >> /data/log/syslog` |
| Zephyr | `fs write /lfs/log/syslog 48 6f 0a`, which are the bytes of "Ho" |

`/log` has the same as a text:

```sh
echo "A new line" >> /tmp/log/syslog
sleep 1
curl http://localhost:8000/log
```

```
The first line
A new line
```

In the terminal of the container:

```
Serving static from /web and log from /log/syslog on http://0.0.0.0:8000
[LOG] Opened /log/syslog
[HTTP] GET /log
```

Ctrl-C stops the program. **In the simulator of Zephyr, Ctrl-C ends the whole simulator.** There, run it in the background too. If it runs in the background, `ocre logs log` shows its output, and `ocre stop log` stops it.

| If this happens | The reason is |
|-----------------|---------------|
| `Failed to listen on http://0.0.0.0:8000` | Another program or container of the device already uses port 8000 |
| `[LOG] Waiting for /log/syslog: No such file or directory` | There is no file `syslog` in the directory yet. The program opens it as soon as it is there |
| `[LOG] Waiting for /log/syslog: Permission denied` | The user who runs Ocre cannot read the file. This is usual for the real `/var/log/syslog` |

## How it works

[`main.c`](main.c) looks at the file ten times each second. A new line goes to the browsers, to the MQTT server, and to a list with the last 200 lines. Whoever opens the page later gets this list first. It also finds a new log, for example if a program for log rotation has replaced the file.

The [web page](web/index.html) is a normal file in the image. [`CMakeLists.txt`](CMakeLists.txt) puts it there, and says what the image needs:

```cmake
    NEEDS
        "network:/net=network,connect,listen,about=For the web page on port 8000 and for the MQTT server"
        "log:/log=directory,ro,about=The directory with the file syslog"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --expose 8000
        --file /web=${CMAKE_CURRENT_LIST_DIR}/web
```

WASI, the system of a container, has no `socket()`. The library [`ocre_socket`](../../README.md#sockets) adds these functions, on top of the files in `/net`.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target log_mirror_forwarder
ocre load -t log_mirror_forwarder build/images/log_mirror_forwarder.tar
ocre run --rm -D /net=net -v /tmp/log:/log:ro log_mirror_forwarder
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Another page:** change `web/index.html`. It needs no compiler, but the image has to be built and loaded again.
- **Another file:** change `LOG_FILE` in `main.c`.
- **Another topic of MQTT:** change `demo/syslog/lines` in `main.c`.

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
