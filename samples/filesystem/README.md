# filesystem

Creates a directory and a file, writes to the file, reads it again, and shows what is in the directory. If they are already there, it removes them first.

It needs the [capability](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#capabilities) `filesystem`, which gives the container a root directory of its own. Its files are deleted together with the container.

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target filesystem
ocre load -t filesystem build/images/filesystem.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board):

```sh
ocre run --rm -k filesystem filesystem
```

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

The number after `dir` and the order of the list can be different.
