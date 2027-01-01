# log_mirror_forwarder

Shows a log file in a web page on port 8000. New lines appear there at once. It can also send them to an MQTT server. It uses the library [Mongoose](https://github.com/cesanta/mongoose).

These instructions are for Linux. The program needs more memory than the other samples, because it keeps the last 200 lines, and uses a WebSocket for each browser.

It needs these files and directories:

| Path | What it is |
|------|------------|
| `/net` | The network, with the driver [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md). It is a server for the web page, and connects to the MQTT server |
| `/log` | The directory with the log. The name of the file has to be `syslog` |
| `/web` | The web page. It is a part of the image, so you do not have to give it |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target log_mirror_forwarder
ocre load -t log_mirror_forwarder build/images/log_mirror_forwarder.tar
```

## Run

First make a directory with a log:

```sh
mkdir -p /tmp/log
echo "The first line" > /tmp/log/syslog
ocre run --rm -D /net=net -v /tmp/log:/log:ro log_mirror_forwarder
```

Open http://localhost:8000 in a browser. Then add a line to the log in another terminal, and it appears in the page. `/log` has the same as a text:

```sh
echo "A new line" >> /tmp/log/syslog
sleep 1
curl http://localhost:8000/log
```

```
The first line
A new line
```

To see the real log of a computer with systemd, add it to the same file, also while the program runs:

```sh
sudo journalctl -f -o short-iso >> /tmp/log/syslog
```

Ctrl-C stops the program.

## Send the lines to an MQTT server

1. Install [Mosquitto](https://mosquitto.org), for example with `sudo apt install mosquitto mosquitto-clients`.
2. Add this to `/etc/mosquitto/mosquitto.conf`. It has no password, so it only accepts programs of the same computer:

   ```
   listener 1883 127.0.0.1
   allow_anonymous true
   ```

3. Restart it with `sudo service mosquitto restart`.
4. In the web page, enter the address `127.0.0.1` and the port `1883`. Except for `localhost`, a name does not work, because Mongoose looks it up with UDP, which the library for sockets does not have.
5. Look at the messages:

   ```sh
   mosquitto_sub -t "demo/syslog/lines"
   ```

## License

This program has the license [GPL-2.0-only](../../LICENSES/GPL-2.0-only.txt), and not Apache-2.0 as [most of this repository](../../README.md#license), because Mongoose has it. The image has the text in the file `/LICENSE`.

You can use and change the program. But if you give it to somebody else, also in a product, you have to give them its source code with the same license. Mongoose can also be [bought](https://www.mongoose.ws/licensing/) with another license. For your own server without Mongoose, start with [echo-server](../echo-server/README.md).
