# messaging

Two programs: `publisher` sends messages to a topic, and `subscriber` shows the messages of all the topics.

They show how containers of one device talk to each other. They need no network, and do not know each other. Here, the publisher runs twice, each time with its own topic, and one subscriber gets the messages of both. Use the subscriber also to see what your own containers send.

## What it needs

| Program | Need | File | Why |
|---------|------|------|-----|
| `publisher` | `topic`, required | `/dev/topic`, with the driver [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) and its options `topic` and `wo` | Each write is one message |
| `publisher` | `tick` | `/dev/tick`, with the driver [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | It says when to send a message. Ocre [adds it by itself](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#automatic-mounts), and then there is one each second |
| `subscriber` | `bus`, required | `/dev/bus`, with the driver [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md#all-the-topics) without `topic` | A directory with all the topics. The program reads the file `.all` in it |

A container cannot send or read messages until you allow it. So without these files, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  topic   /dev/topic   topic,wo   Where to send the messages
For example:
  ocre run -D /dev/topic=messages,topic=NAME,wo ghcr.io/project-ocre/samples/publisher:edge
```

They run on Linux, NuttX and Zephyr. The images have 32 KB and 30 KB.

## Run it

The commands are the same on all the systems. The subscriber starts first, because nobody keeps the messages that were sent before:

```sh
ocre run -d -n subscriber -D /dev/bus=messages,ro ghcr.io/project-ocre/samples/subscriber:edge
ocre run -d -n inside -D /dev/topic=messages,topic=inside,wo -D /dev/tick=timer,every=1s ghcr.io/project-ocre/samples/publisher:edge
ocre run -d -n outside -D /dev/topic=messages,topic=outside,wo -D /dev/tick=timer,every=2s ghcr.io/project-ocre/samples/publisher:edge
```

- `-d` runs a container in the background, and `-n` is its name for the other commands.
- `-D PATH=DRIVER,OPTIONS` puts a virtual file into the container.
- `topic=inside` is the name of the topic. You choose it, and the program does not know it.
- `ro` and `wo` say what the container can do: only read, or only write.
- `every=1s` is the time between two messages.
- If a board cannot download from a registry, [load the images from files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

After some seconds, look at the output of the subscriber:

```sh
ocre logs subscriber
```

At the end, stop and remove the containers:

```sh
ocre stop inside
ocre stop outside
ocre stop subscriber
ocre rm inside
ocre rm outside
ocre rm subscriber
```

## What you see

```
inside: Message 1
inside: Message 2
outside: Message 1
inside: Message 3
inside: Message 4
outside: Message 2
```

The first word is the topic. `inside` sends twice as often as `outside`. The publishers print nothing, so their logs are empty.

If both send at nearly the same moment, the order of these two messages can be different.

| If this happens | The reason is |
|-----------------|---------------|
| The first message is not `Message 1` | The publisher was already running when the subscriber started |
| `The image needs 'topics,ro' in '/dev/bus', and the driver 'messages' gives 'topic,ro'` | The subscriber needs the driver without the option `topic` |
| `The image needs 'topic,wo' in '/dev/topic', and the driver 'messages' gives 'topics,wo'` | The publisher needs the option `topic` |

## How it works

[The publisher](publisher/main.c) waits for the timer, and then writes to `/dev/topic`. Each write is one message, with up to 1024 bytes:

```c
for (count = 1; wait_for_tick(tick, count == 1); count++)
{
    if (dprintf(topic, "Message %d", count) < 0)
```

If the command gives no time, the timer does not run, and the first read is at the end of the file. Then `wait_for_tick()` starts the timer itself: it writes `every 1s` to the same file.

[The subscriber](subscriber/main.c) reads `/dev/bus/.all`. Each read waits for one message. Its first line is the name of the topic, and the rest is what the publisher has written. So the program does not have to know the names of the topics.

A publisher never waits for a subscriber. If there is none, the message is lost, and this is not an error. If a subscriber is too slow, up to 16 messages wait for it, and then it loses the oldest ones.

The files `CMakeLists.txt` say what the images need. This is why Ocre can check it before the programs run. For [the publisher](publisher/CMakeLists.txt):

```cmake
    NEEDS
        "topic:/dev/topic=topic,wo,about=Where to send the messages"
        "tick:/dev/tick=timer,about=When to send one. Each second if it has no time"
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target publisher subscriber
ocre load -t publisher build/images/publisher.tar
ocre load -t subscriber build/images/subscriber.tar
```

Then use the names `publisher` and `subscriber` in the commands above, instead of the long ones. This is for Linux. [Here](../../README.md#on-a-board) is how the files get to a board.

Some ideas:

- **One more topic:** this needs no build. Run `publisher` again, with another name and another `topic`. The subscriber shows it too, without a restart.
- **Separate groups:** this needs no build either. Add `bus=house` to `/dev/bus` and `/dev/topic`. Then the subscriber only gets the messages of the containers with the same bus.
- **Your own message:** change the text in `dprintf()`.
- **Only one topic:** the sample [temperature-display](../temperature-display/README.md) reads one topic, and says when there are no new messages.
