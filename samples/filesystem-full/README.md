# filesystem-full

A program that uses most of the functions of the C library for files, such as `fprintf()`, `fscanf()`, `ftell()` and `freopen()`.

It shows two things: that these functions work in a container, and that such a program only needs 64 KB of memory. Use it to test the files of a device, or to see how to make the memory of your own program small. If you have never used files in a container, begin with [filesystem](../filesystem/README.md).

## What it needs

| Need | Option | Why |
|------|--------|-----|
| `filesystem`, required | The [capability](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#capabilities) `filesystem` | A root directory `/` where the program can write |

A container has no such directory until you give it one. So Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  filesystem   filesystem   capability
For example:
  ocre run -k filesystem ghcr.io/project-ocre/samples/filesystem-full:edge
```

It runs on Linux, NuttX and Zephyr. The image has 55 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm -k filesystem ghcr.io/project-ocre/samples/filesystem-full:edge
```

- `-k filesystem` gives the container a root directory of its own. It is empty at the beginning. The container cannot see the files of the device.
- `--rm` removes the container when the program ends, and its files with it.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

## What you see

The program prints a line for each function that it tries:

```
LibC / POSIX File API Demo
mkdir success: /folder
fopen success: /folder/test.txt
fread: Hello, World!

fgetc: H
fgets: Hello, World!

fscanf: 42
ftell: 49
fgetpos succeeded
fsetpos succeeded
feof: 0
ferror: 0
fileno: 4
freopen succeeded
fclose returned 0
opendir: /folder
Directory listing for: /folder
  .. (type: 3)
  . (type: 3)
  test.txt (type: 4)
```

- The empty lines are right: the text in the file has the end of the line in it.
- `ftell: 49` is the size of the file, because the program goes to its end before.
- The number after `fileno` and the order of the list can be different.
- `type: 3` is a directory, and `type: 4` is a file. On Zephyr, `.` and `..` are not in the list.

## How it works

[`main.c`](main.c) writes four times to the file `/folder/test.txt`, each time with another function. Then it reads the file again and again, also with different functions, and `rewind()` goes back to its beginning.

What it writes is in a buffer first. Only `fflush()` really writes it, so this is where an error such as a full disk appears:

```c
fwrite("Hello, World!\n", sizeof(char), 14, file);
fputc('A', file);
fputs("Line of text\n", file);
fprintf(file, "Formatted number: %d\n", 42);

// The functions above only write to a buffer, so an error such as a full disk can appear here
if (fflush(file) != 0 || ferror(file)) {
```

[`CMakeLists.txt`](CMakeLists.txt) sets the memory. The memory of WebAssembly has pages of 64 KB, so this is the smallest size:

```cmake
target_link_options(filesystem-full.wasm
    PRIVATE
    -z stack-size=8192
    -Wl,--initial-memory=65536  # Minimum size of linear memory
    -Wl,--max-memory=65536      # Maximum size of linear memory
)
```

The stack is a part of this memory. Its default size is 64 KB, which would not fit, so it has 8 KB here. [Memory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#memory) explains these options.

The same file says that the image needs the capability, with `--capability filesystem`. This is why Ocre can check it before the program runs.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target filesystem-full
ocre load -t filesystem-full build/images/filesystem-full.tar
ocre run --rm -k filesystem filesystem-full
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Other functions:** try `rename()` or `truncate()` after `fclose()`. Not all the functions work everywhere: [this list](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#differences-between-the-systems) has the differences between the systems.
- **More memory:** if you use `malloc()`, or larger buffers, make `--initial-memory` and `--max-memory` larger. Both must be a multiple of 65536.
- **A small memory for your own program:** copy `target_link_options()` to its `CMakeLists.txt`.
