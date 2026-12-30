# shared-filesystem

Two containers that use the same directory. `shared-filesystem-writer` writes a file, and `shared-filesystem-reader` reads it.

Both need the directory `/shared`. Here, it is a [volume](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/cli/ocre.md#volumes), which stays when the containers are removed.

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target shared-filesystem-writer shared-filesystem-reader
ocre load -t shared-filesystem-writer build/images/shared-filesystem-writer.tar
ocre load -t shared-filesystem-reader build/images/shared-filesystem-reader.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board). The writer has to run first. With `:ro`, the reader cannot change anything:

```sh
ocre run --rm -v shared:/shared shared-filesystem-writer
ocre run --rm -v shared:/shared:ro shared-filesystem-reader
```

The reader prints what the writer has written:

```
Shared filesystem reader started
fopen success: shared/shared_data.txt
fread: 11 bytes
buffer read = Hello World
fclose returned 0
Reader completed successfully
```

To remove the volume:

```sh
ocre volume rm shared
```
