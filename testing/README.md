# Programs for tests

Ocre and this repository use these programs for their tests. They are not examples: look at the [samples](../README.md#samples) for how to write a program for Ocre.

Build and run one of them from the root of the repository, in the same way as a sample:

```sh
cmake -B build
cmake --build build --target print_args
ocre load -t print_args build/images/print_args.tar
ocre run --rm print_args one two
```

The images are also in `ghcr.io/project-ocre/testing/NAME`.

| Program | What it does | Options of `ocre run` |
|---------|--------------|-----------------------|
| `big-sample` | A program of about 1 MB, which prints about 800 KB | |
| `cat` | Writes its input to its output. With the argument `-e`, it writes to the standard error | |
| `ocre_api` | Tests the library [`ocre_api`](../README.md#ocre_api) | At the top of [main.c](ocre_api/main.c) |
| `ocre_api_led` | Blinks a LED with `ocre_api.h`. For `led0` of the board, it writes `0` to turn it on | `-D /dev/gpio/led0=gpio,name=led0,out` |
| `ocre_api_publisher` | Sends a message every two seconds with `ocre_api.h` | `-D /dev/bus/test.topic=messages,topic=test.topic,wo` |
| `ocre_api_subscriber` | Shows the messages of `ocre_api_publisher` | `-D /dev/bus=messages,ro` |
| `ocre_api_timer` | Prints a line each second with `ocre_api.h` | |
| `print_args` | Prints its arguments and environment variables | |
| `pthread` | Starts four threads, which print for ten seconds | |
| `return0`, `return1` | End at once, with the exit code 0 or 1 | |
| `sleep5_return0` | Waits for five seconds, and ends with the exit code 0 | |
| `socket`, `socket_threads` | Test the library [`ocre_socket`](../README.md#sockets), without and with threads | `-k networking` |
| `timer` | Tests the library [`ocre_timer`](../README.md#posix-timers) | |
| `timerfd`, `timerfd_threads` | Test the library [`ocre_timerfd`](../README.md#timerfd), without and with threads | |

The programs that test a library end with the exit code 0 if everything works. Some of them need `/dev/timerfd`. Their images say so, and Ocre then adds it by itself.

`socket` and `socket_threads` have another test, for a network that only allows a part. Give them the options of the driver, and say what is allowed:

```sh
ocre run --rm -D /net=net,connect socket --limited connect
ocre run --rm -D /net=net,listen=8000 socket --limited listen
```
