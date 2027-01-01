# shared-filesystem

Two programs that use the same directory: `shared-filesystem-writer` writes a file, and `shared-filesystem-reader` reads it.

This is the simplest way for containers to exchange data. The data also stays when both containers are gone. Use it for settings, measurements or a log. For messages that are only important now, the sample [messaging](../messaging/README.md) is better.

## What it needs

| Program | Need | Directory | Why |
|---------|------|-----------|-----|
| `shared-filesystem-writer` | `shared`, required | `/shared` | It writes the file `/shared/shared_data.txt` |
| `shared-filesystem-reader` | `shared`, required | `/shared`, and `ro` is enough | It reads this file |

Both need the same [volume](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/cli/ocre.md#volumes) or directory. Without it, Ocre does not create the container, and says what is missing:

```
Failed to create container: The image needs more than what was given.
  shared   /shared   directory   A volume or directory for both containers
For example:
  ocre run -v VOLUME:/shared ghcr.io/project-ocre/samples/shared-filesystem-writer:edge
```

They run on Linux, NuttX and Zephyr. The images have 33 KB and 32 KB.

## Run it

The commands are the same on all the systems. The writer has to run first:

```sh
ocre run --rm -v shared:/shared ghcr.io/project-ocre/samples/shared-filesystem-writer:edge
ocre run --rm -v shared:/shared:ro ghcr.io/project-ocre/samples/shared-filesystem-reader:edge
```

- `-v shared:/shared` puts the volume with the name `shared` in the directory `/shared` of the container. The first command creates it.
- With `:ro`, the reader can only read. It cannot change anything there.
- `--rm` removes the container when the program ends. The volume stays.
- If a board cannot download from a registry, [load the images from files](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

At the end, this removes the volume and the file in it:

```sh
ocre volume rm shared
```

### With a directory of the device

A directory works too, and then you can also use the file without a container. It has to exist before. The path in the option is then absolute, and different on each system:

| System | Create the directory | Option for the writer | Show the file |
|--------|----------------------|-----------------------|---------------|
| Linux | `mkdir /tmp/shared` | `-v /tmp/shared:/shared` | `cat /tmp/shared/shared_data.txt` |
| NuttX | `mkdir /data/shared` | `-v /data/shared:/shared` | `cat /data/shared/shared_data.txt` |
| Zephyr | `fs mkdir /lfs/shared` | `-v /lfs/shared:/shared` | `fs read /lfs/shared/shared_data.txt` |

If you use the daemon on Linux, its user must be allowed to [use the directory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Packages.md#mount-a-directory).

## What you see

The writer:

```
Shared filesystem writer started
Directory exists: /shared
fopen success: /shared/shared_data.txt
fwrite returned 11 bytes
fclose returned 0
Writer completed successfully
```

The reader:

```
Shared filesystem reader started
fopen success: shared/shared_data.txt
fread: 11 bytes
buffer read = Hello World
fclose returned 0
Reader completed successfully
```

| If this happens | The reason is |
|-----------------|---------------|
| `fopen failed for "shared/shared_data.txt": No such file or directory (44)` | The writer did not run before, or it had another volume |
| `The image needs 'directory' in '/shared', and these options of the driver 'bind' give 'directory,ro'` | The writer has a volume with `:ro`, so it could not write |

## How it works

Both programs only use `fopen()`, `fwrite()`, `fread()` and `fclose()`. They do not know that `/shared` is a volume, or that there is another container. The code is in [the writer](shared-filesystem-writer/main.c) and [the reader](shared-filesystem-reader/main.c).

Here, the reader starts when the writer has ended. If both run at the same time, Ocre does not coordinate them: the reader could find an empty or incomplete file.

The files `CMakeLists.txt` say what the images need. This is why Ocre can check it before the programs run. For [the writer](shared-filesystem-writer/CMakeLists.txt):

```cmake
    NEEDS
        "shared:/shared=directory,about=A volume or directory for both containers"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --volume /shared
```

`--volume` says that the program writes in this directory. [The reader](shared-filesystem-reader/CMakeLists.txt) has no `--volume`, and its need is `directory,ro`. So it accepts `:ro`, and the writer does not.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target shared-filesystem-writer shared-filesystem-reader
ocre load -t shared-filesystem-writer build/images/shared-filesystem-writer.tar
ocre load -t shared-filesystem-reader build/images/shared-filesystem-reader.tar
ocre run --rm -v shared:/shared shared-filesystem-writer
ocre run --rm -v shared:/shared:ro shared-filesystem-reader
```

This is for Linux. [Here](../../README.md#on-a-board) is how the files get to a board.

Some ideas:

- **Another text:** change `data` in the program of the writer. The reader has a buffer for 31 characters, so make `BUF_SIZE` larger for a longer text.
- **A log:** open the file with `"a"` instead of `"w"`. Then each run of the writer adds its text at the end.
- **Another directory:** change it in one of the programs, and in its `CMakeLists.txt`. The two containers can have the same volume in different directories. Only the name of the file has to be the same.
