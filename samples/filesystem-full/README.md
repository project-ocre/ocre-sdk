# filesystem-full

Uses more of the functions of the C library for files than [filesystem](../filesystem/README.md), such as `fprintf()`, `fscanf()`, `ftell()` and `freopen()`. It works with only 64 KB of memory.

It needs the [capability](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#capabilities) `filesystem`, which gives the container a root directory of its own. Its files are deleted together with the container.

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target filesystem-full
ocre load -t filesystem-full build/images/filesystem-full.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board):

```sh
ocre run --rm -k filesystem filesystem-full
```

```
LibC / POSIX File API Demo
mkdir success: /folder
fopen success: /folder/test.txt
fread: Hello, World!

fgetc: H
fgets: Hello, World!

fscanf: 42
...
```

At the end, it shows what is in the directory.
