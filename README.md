# Ocre SDK

Samples, libraries and tools for programs that run in [Ocre](https://github.com/project-ocre/ocre-runtime), a container runtime for Linux, NuttX and Zephyr. The programs are in C, and compile to WebAssembly.

A container does not need functions of Ocre. It uses the ones of its C library, and gets timers, pins, messages and connections as [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md).

## Build your first sample

You need Git, CMake 3.20 or newer, Make or Ninja, and Python 3.12 or newer. You do not need Docker. CMake downloads the compiler by itself, which is about 120 MB. If you only have Ninja, and not Make, use `cmake -B build -G Ninja` instead of `cmake -B build`, here and in the pages of the samples.

```sh
git clone https://github.com/project-ocre/ocre-sdk.git
cd ocre-sdk
cmake -B build
cmake --build build --target hello-world
```

This makes the image `build/images/hello-world.tar`. To run it, [install Ocre](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Packages.md), and then:

```sh
ocre load -t hello-world build/images/hello-world.tar
ocre run --rm hello-world
```

`-t` gives the image a short name. Without it, the name is the one in the file: `ghcr.io/project-ocre/samples/hello-world:latest`. If you change the program, build and load it again.

If you have built Ocre as in its [quick start](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/QuickStart.md) instead, `ocre` only works in its build directory. So go there, and give `ocre load` the whole path of the image. In a container of Docker, the image has to be in a directory that the container can see, such as the one of `ocre-runtime`.

Then continue with [blink](samples/blink/README.md), which shows how a program uses virtual files.

### On a board

The same file is for every board. A board with a network can load it from your computer. Start a web server there:

```sh
python3 -m http.server 8000 --directory build/images
```

And then on the board, with the address of your computer:

```sh
ocre load -t hello-world http://192.168.1.2:8000/hello-world.tar
ocre run --rm hello-world
```

There are [other ways](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device), also without a network.

## Samples

Each sample has a page with its commands, and with what you see. The name of the target is the name of the program.

| Sample | What it shows | What you need |
|--------|---------------|---------------|
| [hello-world](samples/hello-world/README.md) | The smallest program, and how to build an image with Docker or Podman. **Start here** | Nothing |
| [blink](samples/blink/README.md) | A LED and a timer | A LED, or only a file on Linux |
| [button](samples/button/README.md) | How to wait for a button | A board with a button, or the simulator of NuttX |
| [temperature-sensor](samples/temperature-sensor/README.md), [temperature-display](samples/temperature-display/README.md) | Two containers that share one topic | Nothing |
| [messaging](samples/messaging/README.md): `publisher`, `subscriber` | Several containers send messages, and one gets all of them | Nothing |
| [filesystem](samples/filesystem/README.md), [filesystem-full](samples/filesystem-full/README.md) | Files and directories | Nothing |
| [shared-filesystem](samples/shared-filesystem/README.md): `shared-filesystem-writer`, `shared-filesystem-reader` | Two containers that share a volume | Nothing |
| [echo-server](samples/echo-server/README.md) | A TCP server with the functions for sockets | A network |
| [webserver](samples/webserver/README.md), [webserver-complex](samples/webserver-complex/README.md) | Web servers with the library Mongoose | A network |
| [modbus-server](samples/modbus-server/README.md) | A device for Modbus TCP | A network |
| [log_mirror_forwarder](samples/log_mirror_forwarder/README.md) | A log in a web page, a file in the image, and MQTT | A network |

The samples `webserver`, `webserver-complex` and `log_mirror_forwarder` contain the library Mongoose, so they have the [license](#license) GPL-2.0-only.

There are no samples for a single board. The command that creates the container says which pin it gets, so the same image works on every board.

The directory [testing](testing/README.md) has programs for the tests of Ocre.

### More about the build

- **All of them:** without `--target`, `cmake --build build` builds everything. `build/images` has the images, and `build/dist` the `.wasm` files.
- **Only one, in its own directory:** `cmake -B build` and `cmake --build build` also work in the directory of a sample, such as `samples/blink`. The image is then `build/blink.tar`.
- **Another tag:** `cmake -B build -DOCRE_IMAGE_TAG=1.0` changes the tag of the images, which is `latest` by default. It is also their version.
- **Your own program:** add this repository to your project with `git submodule add https://github.com/project-ocre/ocre-sdk.git`, and use the `CMakeLists.txt` of a sample as an example. [With CMake](#with-cmake) explains how to make the image.

CMake looks for the compiler, the [WASI SDK](https://github.com/WebAssembly/wasi-sdk), in this order:

1. `WASI_SDK_PATH`, given with `cmake -DWASI_SDK_PATH=/path/to/wasi-sdk` or as an environment variable
2. `/opt/wasi-sdk`, where the [devcontainers](https://github.com/project-ocre/ocre-runtime/blob/main/docs/building/Devcontainers.md) of Ocre have it
3. Otherwise, it downloads version 29 to the directory `.wasi-sdk` of this repository, and checks it. This only happens once, on Linux and macOS, with an x86 or Arm processor of 64 bits.

### Images without a build

The images are also in a registry. The tag `edge` has the newest ones of the main branch with [signatures](docs/ocre-image.md#signatures). So this needs nothing from this repository:

```sh
ocre run --rm ghcr.io/project-ocre/samples/hello-world:edge
```

The registry has these tags:

| Tag | Image |
|-----|-------|
| `edge` | The newest one of the main branch that is signed |
| `X.Y.Z`, `X.Y`, `latest` | The ones of a release. They are always signed |
| `main` | The newest one that CI has built from the main branch |
| `X.Y.Z-candidate` | The one that CI has built for a release |

CI has no keys, so `main` and `X.Y.Z-candidate` are not signed at first. The owner of the keys signs them later, and then moves the other tags. The signatures are stored next to the image, which stays the same. So `main` and `edge` can be the same signed image.

## OCI images

An image for Ocre is a normal [OCI image](https://github.com/opencontainers/image-spec), as the ones of Docker and Podman. [`tools/ocre-image`](docs/ocre-image.md) makes one from a `.wasm` file. It only needs Python 3.12 or newer: no Docker, no account and no other packages. `ocre-image build --help` shows all the options.

```bash
tools/ocre-image build -t hello:1.0 -o hello.tar hello.wasm
ocre load hello.tar
ocre run --rm hello:1.0
```

What comes after the file are the arguments of the program, if `ocre run` gives none:

```bash
tools/ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar \
  --need server:/dev/server=connection,about="Where to send the values" \
  --need led:/dev/led=pin,out,optional \
  --env MODE=auto --version 1.0 --license Apache-2.0 \
  hello.wasm --interval 10
```

| Option | What it does |
|--------|--------------|
| `-t NAME` | The name: `ghcr.io/user/hello:1.0`, or `hello:1.0` for an image that only stays on this computer. Docker only finds an image with a full name, and it needs the [containerd image store](https://docs.docker.com/engine/storage/containerd/) for images that are not for Linux |
| `-o FILE` | The tar file. Without it, the standard output |
| `--need NAME:NEED` | Something that the container [needs](#needs) |
| `--capability NAME` | A capability that it needs, such as `filesystem`. Add `,optional` if it also works without |
| `--memory SIZE` | The memory that it needs, such as `512K` or `2M` |
| `--runtime ENGINE/INTERFACE` | The only runtime engine that can run it. Normally, Ocre chooses one |
| `--env NAME=VALUE` | An environment variable. `ocre run -e` replaces it |
| `--volume PATH` | A directory where the program writes |
| `--file PATH=FILE` | Another file in the image, or all the files of a directory. The program can only read them, except in a `--volume` |
| `--expose PORT` | A port where it is a server. This is only information |
| `--title`, `--description`, `--version`, `--revision`, `--license`, `--source`, `--documentation` | Information for people and registries |
| `--describe-needs` | Adds the needs to the description, in plain words, for the web pages of registries |
| `--label NAME=VALUE` | Any other information |
| `--platform PLATFORM[=FILE]` | Several [platforms](#platforms) |
| `--compression gzip` | A smaller file. But a board needs 41 KB more memory to load it, so the default is `none` |
| `--sign-key FILE` | [Sign](#sign-an-image) the image with this private key. Several keys make several signatures |
| `--sign-with openssl\|cosign` | The program that signs, `openssl` by default |
| `--artifact` | A [Wasm OCI Artifact](https://tag-runtime.cncf.io/wgs/wasm/deliverables/wasm-oci-artifact/) instead. It has no place for arguments, needs and other settings |
| `--from FILE.toml` | [Options from a file](#options-from-a-file) |

The same options and files always give the same bytes, so also the same digest. Only with `--compression gzip`, it also depends on the version of zlib. A [signature](#sign-an-image) is different each time, so then the file is too, but the digest of the image is not. The time in the image is 1970, or the one in the environment variable `SOURCE_DATE_EPOCH`, in seconds.

### Needs

An image says what its container needs, and `ocre run` tells the user what is missing. Each need has a name, which only has to be different from the others:

| Need | Meaning |
|------|---------|
| `PATH=PROTOCOL` | A virtual file, with what the program can do with it, and not with the name of a driver. So the user can choose the driver |
| `env=NAME` | An environment variable that the user has to set |

After it, there can be:

- the words of the protocol, such as `out` for `pin`
- `optional`: without it, the container cannot be created if this is missing
- `about=TEXT`: an explanation for the user

These are the protocols:

| Protocol | Words |
|----------|-------|
| `connection` | `ro`, `wo`, `half-close` |
| `server` | `half-close` |
| `packets`, `packet-server` | |
| `network` | `connect`, `listen`, `udp` |
| `topic`, `topics` | `ro`, `wo`, `lost` |
| `pin` | `in`, `out`, `edge` |
| `registers` | `width=1`, `width=2`, `width=4`, `ro` |
| `timer`, `timerfd`, `random`, `null` | |
| `file`, `directory`, `device` | `ro` |

If an application has its own driver, its protocol has a prefix with a dot, such as `com.example.camera`. A `\` before a comma makes it a part of the text, as for `ocre run -D`.

### Platforms

By default, the platform is `wasip1/wasm`. If the program needs the instructions of `lime1`, use `--platform wasip1/wasm/lime1`.

An image can also have files that are compiled for a processor (AOT). Ocre then chooses the right one. Only the first platform here uses `hello.wasm`, which is also the name of the program in all of them:

```bash
tools/ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar \
  --platform wasip1/wasm --platform wasip1/arm/v8m=hello.aot hello.wasm
```

### Options from a file

The file has the long names of the options. `program` is the `.wasm` file, and `arguments` are the ones of the program. Paths start in the directory of this file. An option in the command line replaces the one in the file. The ones that are possible more than once are added:

```toml
tag = "ghcr.io/user/hello:1.0"
program = "hello.wasm"
arguments = ["--interval", "10"]
need = ["led:/dev/led=pin,out,optional"]
env = ["MODE=auto"]
```

```bash
tools/ocre-image build --from hello.toml -o hello.tar
```

### With CMake

`ocre.cmake` has a function that does the same. It adds `hello.tar` to the build:

```cmake
add_executable(hello.wasm main.c)

ocre_image(TARGET hello.wasm NAME ghcr.io/user/hello:1.0
    NEEDS "led:/dev/led=pin,out,optional"
    ENV "MODE=auto"
    OPTIONS --version 1.0
    CMD --interval 10
)
```

`OPTIONS` can have any other option of `ocre-image build`. A path in it begins in the directory of this `CMakeLists.txt`, and not in the build directory. `CMD` is the last one, and everything after it is for the program. `OUTPUT` changes the name of the file.

The image is made again if the program changes, or a file that the options name, or something in a directory of `--file`. A value can have every character except a new line. Only `OPTIONS` can have generator expressions, such as `--file /data=$<TARGET_FILE:data>`. The generators for Make and Ninja work with CMake 3.20, and the ones for Xcode and Visual Studio need 3.21.

### Upload it to a registry

```bash
docker login ghcr.io
tools/ocre-image push hello.tar
```

The registry is the one in the name of the image. To upload it with other names, write them after the file. The login is the one of `docker login` or `podman login`. Without both programs, give it with `-u USER --password-stdin`:

```bash
tools/ocre-image push -u user --password-stdin hello.tar ghcr.io/user/hello:latest < password.txt
```

`--plain-http` is for a registry without encryption. It also accepts the files of Docker, Podman and skopeo in the OCI format.

### Sign an image

With a signature, people can check that the image comes from you. The key is of the type ECDSA P-384, and you make it only once. P-521 is also possible:

```bash
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-384 -pkeyopt ec_param_enc:named_curve -aes256 -out private.pem
openssl pkey -in private.pem -pubout -out public.pem
tools/ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar --sign-key private.pem hello.wasm
tools/ocre-image push hello.tar
```

`openssl` asks for the password of the key. Keep `private.pem` secret, and give `public.pem` to the people who use the image. The signature has the format of [cosign](https://github.com/sigstore/cosign) 3, so this also checks it:

```bash
cosign verify --key public.pem --insecure-ignore-tlog=true ghcr.io/user/hello:1.0
```

With `--sign-with cosign`, the key is one of cosign, or the address of a key that cosign can use. `cosign generate-key-pair` makes keys of the type P-256, which are not possible. The [page of ocre-image](docs/ocre-image.md#signatures) explains how to import the key from above, how to sign with two keys, and how to sign a file that already exists.

`podman load` refuses a file with a signature. Use `podman pull oci-archive:hello.tar:1.0` instead, with the tag at the end.

### Try it on a board, without a registry

```bash
tools/ocre-image serve hello.tar
```

This is a small registry in this computer, for the boards in the same network. It prints the command to type on the board, such as `ocre pull --plain-http 192.168.1.2:5000/user/hello:1.0`. It has no encryption and no password, so everybody in the network can download the image while it runs. Nobody can change anything. `--port` changes the port. Docker can pull from it too, but says `server gave HTTP response to HTTPS client` if the address is not in `insecure-registries` of its `daemon.json`.

### Tests of ocre-image

```bash
python3 tools/test_ocre_image.py
```

They need no internet. This one uses the images with the real tools and container engines: Podman with crun, containerd with its shim for wasmtime, Docker, skopeo, oras, wkg, cosign and two registries. It needs Docker, and downloads the others into a container:

```bash
python3 tools/test_compatibility.py
```

`tools/needs.txt` and `tools/references.txt` have cases for the needs and the names of images. The unit tests of Ocre use the same files.

## Libraries

These are for programs that were written for something else. A new program does not need them, except for [sockets](#sockets): use the virtual files directly.

### timerfd

WASI does not have the `timerfd` of Linux. The library `ocre_timerfd` adds it, with the header `sys/timerfd.h`, so programs that use it do not have to change:

```cmake
target_link_libraries(my-image.wasm
    PRIVATE
    ocre_timerfd
)
```

It uses the [driver `timerfd`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timerfd.md) of Ocre. Without this virtual file, `timerfd_create()` fails with `ENODEV`:

```sh
ocre run -D /dev/timerfd=timerfd my-image
```

`timerfd_create()`, `timerfd_settime()` and `timerfd_gettime()` work as in Linux. Only `TFD_TIMER_CANCEL_ON_SET` is not supported, and the only clocks are `CLOCK_REALTIME` and `CLOCK_MONOTONIC`.

### POSIX timers

WASI does not have `timer_create()` either. The library `ocre_timer` adds it, with `timer_settime()`, `timer_gettime()`, `timer_getoverrun()` and `timer_delete()`. The program includes `time.h` and `signal.h`, as on other systems. The functions of the timers are called by a thread, so set `OCRE_THREADS` before `ocre.cmake` is included:

```cmake
set(OCRE_THREADS TRUE)
include(/path/to/ocre-sdk/ocre.cmake)
```

```cmake
target_link_libraries(my-image.wasm
    PRIVATE
    ocre_timer
)
```

```c
#include <signal.h>
#include <time.h>

static void tick(union sigval value)
{
    /* Each second, in another thread */
}

...

timer_t timer;
struct sigevent event = {.sigev_notify = SIGEV_THREAD, .sigev_notify_function = tick};
const struct itimerspec times = {.it_value = {.tv_sec = 1}, .it_interval = {.tv_sec = 1}};

timer_create(CLOCK_MONOTONIC, &event, &timer);
timer_settime(timer, 0, &times, NULL);
```

It is on top of `timerfd`, so the container needs the same virtual file:

```sh
ocre run -D /dev/timerfd=timerfd my-image
```

This is different from other systems:

- There is no `SIGEV_SIGNAL`, because WASI has no signals that interrupt a program. `timer_create()` fails with `ENOTSUP`, also with `NULL` instead of the `struct sigevent`, which means the same. `alarm()` and `setitimer()` do not exist.
- One thread calls the functions of all the timers, one after the other. If a function is slow, the others wait, and `timer_getoverrun()` tells how many times were missed. It is one of the [threads](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md) that a container can have. `sigev_notify_attributes` is ignored.
- Without `OCRE_THREADS`, only `SIGEV_NONE` works: the program asks with `timer_gettime()` how much time is left.
- There can be 32 timers. Each one is an open virtual file, and the thread needs one more. On NuttX and Zephyr, a container can only have `CONFIG_OCRE_VFS_MAX_FILES` of them, which is 16 by default. So there, 15 timers are possible with `SIGEV_THREAD`, or fewer if the program has other virtual files open. The next `timer_create()` fails with `EMFILE`.
- The only clocks are `CLOCK_REALTIME` and `CLOCK_MONOTONIC`.

If the program can wait with `poll()` or `read()`, `timerfd` is simpler, and needs no thread.

### Sockets

WASI preview 1 does not have `socket()`, `connect()`, `getaddrinfo()` and other functions for the network. The library `ocre_socket` adds them for TCP, with the usual headers such as `sys/socket.h` and `netdb.h`. Many programs do not have to change:

```cmake
target_link_libraries(my-image.wasm
    PRIVATE
    ocre_socket
)
```

Without CMake, compile the two files together with the program:

```sh
/opt/wasi-sdk/bin/clang -Os -Iocre-sdk/include-socket -o my-image.wasm main.c ocre-sdk/socket.c ocre-sdk/netdb.c
```

It uses the [driver `net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) of Ocre, so the image needs no functions of the runtime engine for sockets:

```sh
ocre run -D /net=net my-image
```

The library looks for the network in `/dev/network`, and then in `/net`, which is where `-k networking` puts it. For another path, set the environment variable `OCRE_NETWORK` of the container, for example with `-e OCRE_NETWORK=/my/network`. Without a network, `socket()` fails with `ENETDOWN`. If the options of the driver do not allow something, such as a server with `-D /net=net,connect`, `bind()` or `connect()` fails with `EACCES`. The images of the samples say that they need it in `/net`, so there `ocre run` refuses another path.

It works with IPv4 and IPv6, with and without `O_NONBLOCK`, with `poll()` and `select()`, and with [threads](#posix-timers) if `OCRE_THREADS` is set.

This does not work, and fails with an error:

| What | Error |
|------|-------|
| UDP and other types of sockets. For UDP, there is [another library](#udp) | `EPROTONOSUPPORT` |
| `bind()` to one address. A server always listens on all of them, so use `0.0.0.0` or `::` | `EADDRNOTAVAIL` |
| `connect()` after `bind()` with a port | `EOPNOTSUPP` |
| The flags of `send()` and `recv()`, such as `MSG_PEEK`, except for `MSG_DONTWAIT`, `MSG_NOSIGNAL` and `MSG_WAITALL` | `EOPNOTSUPP` |
| To enable `SO_REUSEPORT`, `SO_LINGER` or `IPV6_V6ONLY`, or to set the times of `SO_KEEPALIVE` | `ENOPROTOOPT` |

This is different from other systems:

- **Names:** `getaddrinfo()` does not look up the name. It returns an address that only this program understands, such as `240.0.0.1`, and `connect()` looks up the name. So `getaddrinfo()` also succeeds for a name that does not exist, and then `connect()` fails with `EHOSTUNREACH`. Do not show this address, or send it to another program. The names of services are only `http` and `https`. There is no `gethostbyname()` or `getnameinfo()`.
- **Addresses:** `accept()` and `getpeername()` do not know the address of a client. They return `0.0.0.0` or `::`, with the port 0. `getsockname()` only knows the port of a server.
- **A server with IPv4** also accepts clients with IPv6. Clients can already connect after `bind()`, before `listen()`. The second argument of `listen()` has no effect.
- **Options without effect:** `SO_REUSEADDR` and `SO_KEEPALIVE` are always enabled. `TCP_NODELAY`, `SO_SNDBUF` and `SO_RCVBUF` succeed, but change nothing.
- **`SO_ERROR`** only tells the result of `connect()`. If a connection breaks later, `read()` and `write()` tell the reason.
- **`poll()`** returns `POLLNVAL` for a socket before `connect()`, `bind()` with a port, or `listen()`.
- **`FIONREAD`** only tells if there is something to read, not how much.
- **The numbers of the descriptors** are larger than `FD_SETSIZE`. `select()` works, but a program that compares them with it does not.

On NuttX and Zephyr, a container can have fewer connections. NuttX only has IPv4, and `shutdown()` with `SHUT_WR` is not possible on Zephyr. The pages of [`net`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md#differences-between-the-systems) and [`tcp_server`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/tcp_server.md#differences-between-the-systems) have the differences.

#### UDP

The library `ocre_socket` has no UDP yet. A new program can open the [files for UDP](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/net.md) of the driver `net`, such as `/net/udp/HOST:PORT`, without any library. For a program that already uses `sendto()` and `recvfrom()`, the runtime engine of Ocre has its own functions, with the library `socket_wasi_ext`. Its two files must be from the same version as the runtime engine, so they are not in this repository:

- The archive of a release has them in `ocre-sdk/lib-socket`.
- In a clone of the repository, give the absolute path of the runtime engine, which is a submodule of [ocre-runtime](https://github.com/project-ocre/ocre-runtime): `cmake -DWAMR_ROOT=/path/to/ocre-runtime/wasm-micro-runtime ..`. It can also be an environment variable.

```cmake
ocre_need_network()

target_link_libraries(my-image.wasm
    PRIVATE
    socket_wasi_ext
)
```

`ocre_need_network()` explains what to do if the files are missing. The program has to include `wasi_socket_ext.h` after `sys/socket.h`, and the container needs the [capability `networking`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#network). An image can only use one of the two libraries. No sample needs this one.

### ocre_api

**This library is deprecated.** The compiler gives a warning when a program includes `ocre_api.h`. To use it without the warning, until your program is changed, define `OCRE_API_NO_WARNING`:

```cmake
target_compile_definitions(my-image.wasm PRIVATE OCRE_API_NO_WARNING)
```

Older versions of Ocre had the capability `ocre:api`, with functions such as `ocre_timer_create()`. The library `ocre_api` has the same functions and the same header `ocre_api.h`, but it is a part of the container, and uses virtual files. So an old program only has to be compiled again. For a new program, use the virtual files instead: [this page](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/FromOcreApi.md) has a replacement for each function.

Instead of `-k ocre:api`, give the container the virtual files that it needs. They are always in the same places:

| The program uses | Options |
|------------------|---------|
| Timers | `-D /dev/timerfd=timerfd` |
| Messages | `-D /dev/bus=messages`, and with `,ro` if it only subscribes |
| Only publishes one topic, such as `test/topic` | `-D /dev/bus/test.topic=messages,topic=test.topic,wo` |
| A pin that is an output, with its port and number | `-D /dev/gpio/PORT/PIN=gpio,port=LABEL,pin=PIN,out` |
| A pin that is an input | `-D /dev/gpio/PORT/PIN=gpio,port=LABEL,pin=PIN,pull=up` |
| Changes of this input | The same, with `,edge=both` at the end |
| A pin with a name, such as `led0` | `-D /dev/gpio/led0=gpio,name=led0,out`, or `-D /dev/gpio/sw0=gpio,name=sw0,edge=both` for an input |

`LABEL` is the name of the port in the devicetree. `PORT` is the number that the program uses for it. On the B-U585I-IOT02A, 0 is `gpioa`, 1 is `gpiob`, and so on. For example, a program that blinks the LED of this board, with the port 7 and the pin 7, needs:

```sh
ocre run -D /dev/timerfd=timerfd -D /dev/gpio/7/7=gpio,port=gpioh,pin=7,out my-image
```

And if it also waits for the button, with the port 2 and the pin 13:

```sh
ocre run -D /dev/timerfd=timerfd -D /dev/gpio/7/7=gpio,port=gpioh,pin=7,out -D /dev/gpio/2/13=gpio,port=gpioc,pin=13,pull=up,edge=both my-image
```

This needs a version of Ocre where each pin is a [directory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/gpio.md) with the files `value` and `edge`.

If a file is missing, the library writes its path to the standard error.

This is different from before:

- There are no sensors, because there is no driver for them yet. The compiler says so.
- `1` means high for a pin that is given by `port` and `pin`. With `name`, it means on, as for all the virtual files. For an old program that turns on the LED with `0`, use `port` and `pin` also for `/dev/gpio/led0`.
- An event of a pin that was configured by its name does not say which one it is.
- To publish a message is not an error if nobody has subscribed.
- The names of the topics have other [rules](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md#options). So the library writes a `/` as `.`, and other characters that are not allowed, such as capital letters, as `_` and two hexadecimal digits. The result has at most 64 characters.
- The first line of a message is the content type. A program that does not use this library has to do the same. Together, they have at most 1024 bytes.
- `uname()` is the one of the C library, and knows nothing about the board.

## Contributing

Do you want to add a sample? Create a directory in `samples` with the program, a `CMakeLists.txt` that makes the image, and a `README.md`. Add it to the `CMakeLists.txt` and the table of the samples in the root, and open a pull request. The `README.md` is also a page of the website of Ocre, which [needs a small file for it](https://github.com/project-ocre/ocre-runtime/blob/main/docs/contributing/RenderDocs.md#samples). So only use links in Markdown, and no links to directories.

## License

| What | License |
|------|---------|
| The library in [`ocre-sdk`](ocre-sdk), which becomes a part of your program | [Apache-2.0 WITH LLVM-exception](ocre-sdk/LICENSE) |
| The three samples with the library [Mongoose](https://github.com/cesanta/mongoose): `webserver`, `webserver-complex` and `log_mirror_forwarder` | [GPL-2.0-only](LICENSES/GPL-2.0-only.txt) |
| Everything else, such as the other samples and `ocre-image` | [Apache-2.0](LICENSE) |

Your own program can have any license, also a commercial one or the GPL. With the exception, you do not have to give the license of the library to the people who get your compiled program.

Each image has its license in the label `org.opencontainers.image.licenses`.
