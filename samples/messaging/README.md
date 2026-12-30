# messaging

Several publishers, each one with its own topic, and one subscriber that gets the messages of all of them.

- `publisher` sends a message regularly. It is one program that runs twice here. It does not know the name of its topic: the command chooses it.
- `subscriber` shows all the messages, and from which topic each one is. It does not have to know the names of the topics.

They use these [virtual files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/README.md):

| Program | File | Driver | What it is |
|---------|------|--------|------------|
| `publisher` | `/dev/tick` | [`timer`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/timer.md) | A line each time that it has to send a message. Without a time, the program chooses one second |
| `publisher` | `/dev/topic` | [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md) with `topic` | Each write is one message |
| `subscriber` | `/dev/bus/.all` | [`messages`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/drivers/messages.md#all-the-topics) without `topic` | Each read is one message, with the name of its topic in the first line |

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target publisher subscriber
ocre load -t publisher build/images/publisher.tar
ocre load -t subscriber build/images/subscriber.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board). The subscriber starts first, because nobody keeps the messages that were sent before:

```sh
ocre run -d -n subscriber -D /dev/bus=messages,ro subscriber
ocre run -d -n inside -D /dev/topic=messages,topic=inside,wo -D /dev/tick=timer,every=1s publisher
ocre run -d -n outside -D /dev/topic=messages,topic=outside,wo -D /dev/tick=timer,every=2s publisher
```

After some seconds, look at the output of the subscriber:

```sh
ocre logs subscriber
```

```
inside: Message 1
inside: Message 2
outside: Message 1
inside: Message 3
inside: Message 4
outside: Message 2
```

To stop and remove the containers:

```sh
ocre kill inside
ocre kill outside
ocre kill subscriber
ocre rm inside
ocre rm outside
ocre rm subscriber
```
