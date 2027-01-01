# filesystem

A program that creates a directory and a file, writes to the file, reads it again, and shows what is in the directory.

It shows that a container uses files as any other program does, with functions such as `mkdir()`, `fopen()` and `opendir()`. Use it to learn where these files are, and how long they stay. [filesystem-full](../filesystem-full/README.md) has more functions.

## What it needs

| Need | Option | Why |
|------|--------|-----|
| `filesystem`, required | The [capability](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#capabilities) `filesystem` | A root directory `/` where the program can write |

A container has no such directory until you give it one. So Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  filesystem   filesystem   capability
For example:
  ocre run -k filesystem ghcr.io/project-ocre/samples/filesystem:edge
```

It runs on Linux, NuttX and Zephyr. The image has 39 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -k filesystem ghcr.io/project-ocre/samples/filesystem:edge
```

- `-k filesystem` gives the container a root directory of its own. It is empty at the beginning. The container cannot see the files of the device.
- `--rm` removes the container when the program ends, and its files with it.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

## What you see

```
Wasm filesystem demo
mkdir success: /folder
fopen success: /folder/test.txt
fwrite returned 14 bytes
fseek returned 0
fread: 14 bytes
buffer read = Hello, World!
fclose returned 0
opendir: /folder
opendir OK! dir = 0x11440
Directory listing for: /folder
  .. (type: 3)
  . (type: 3)
  test.txt (type: 4)
closedir
```

- `type: 3` is a directory, and `type: 4` is a file.
- The number after `dir` and the order of the list can be different.
- On Zephyr, `.` and `..` are not in the list. A program should not expect them.

### The files stay with the container

Without `--rm`, the container and its files are still there when the program has ended. So the second time, the program finds its directory, and removes it first:

```sh
ocre run -n fs -k filesystem ghcr.io/project-ocre/samples/filesystem:edge
ocre start fs
```

`-n fs` is the name of the container. The output of `ocre start` begins with:

```
Wasm filesystem demo
Directory exists: /folder
Existing directory removed.
mkdir success: /folder
```

This deletes the container and its files:

```sh
ocre rm fs
```

## How it works

[`main.c`](main.c) only has functions of the C library, and nothing of Ocre. The paths begin at `/`, which is the directory that the container got with `-k filesystem`.

`fwrite()` can keep the data in a buffer, so an error such as a full disk can appear later. This is why the program also checks the result of the next function:

```c
if (nitems != strlen(data) + 1 || rc != 0) {
    printf("Failed to write \"%s\": %s (%d)\n", FILE_PATH, strerror(errno), errno);
```

[`CMakeLists.txt`](CMakeLists.txt) says that the image needs the capability. This is why Ocre can check it before the program runs:

```cmake
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --capability filesystem
```

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target filesystem
ocre load -t filesystem build/images/filesystem.tar
ocre run --rm -k filesystem filesystem
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Keep the files when the container is removed:** use a [volume](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/cli/ocre.md#volumes) for them.
  1. In `main.c`, change `CWD` to `"/data/"`.
  2. In `CMakeLists.txt`, replace `--capability filesystem` with `--volume /data`, and add `NEEDS "data:/data=directory"` before `OPTIONS`.
  3. Build and load it again, and run it two times with `ocre run --rm -v files:/data filesystem`. The second time, it finds the directory of the first one.
- **Two containers with the same files:** the sample [shared-filesystem](../shared-filesystem/README.md) shows this.
