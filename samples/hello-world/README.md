# hello-world

A program that prints a banner, and ends.

It is the smallest sample. Use it to test if Ocre works on a device, or as the start for your own program. It also shows how to build an image with Docker or Podman.

## What it needs

Nothing. It uses no files and no network, so the command needs no options for them.

It runs on Linux, NuttX and Zephyr. The image has 19 KB.

## Run it

The command is the same on all the systems:

```sh
ocre run --rm ghcr.io/project-ocre/samples/hello-world:edge
```

- `--rm` removes the container when the program ends. The image stays, so the next time there is no download.
- If a board cannot download from a registry, [load the image from a file](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#to-a-device).

## What you see

```
     _      _________  ___   ______________  ______  ____  __
    | | /| / / __/ _ )/ _ | / __/ __/ __/  |/  / _ )/ /\ \/ /
    | |/ |/ / _// _  / __ |_\ \_\ \/ _// /|_/ / _  / /__\  /
    |__/|__/___/____/_/ |_/___/___/___/_/  /_/____/____//_/
                                           powered by Ocre
```

On Zephyr, lines of its log can be before and after the banner.

## How it works

[`main.c`](main.c) only has `printf()`, as a program for any other system. The compiler makes WebAssembly from it, and the result is the same file for all the systems and processors.

[`CMakeLists.txt`](CMakeLists.txt) compiles the program, and makes an image of it:

```cmake
add_executable(hello-world.wasm main.c)

ocre_image(TARGET hello-world.wasm NAME ${OCRE_SAMPLES}/hello-world:${OCRE_IMAGE_TAG})
```

The other samples do the same, and also say there what their program needs.

## Change it

In the root of the [Ocre SDK](../../README.md), the repository `ocre-sdk`, with the [tools](../../README.md#build-your-first-sample) installed:

```sh
cmake -B build
cmake --build build --target hello-world
ocre load -t hello-world build/images/hello-world.tar
ocre run --rm hello-world
```

This is for Linux. [Here](../../README.md#on-a-board) is how the file gets to a board.

Some ideas:

- **Arguments:** change `main()` to `main(int argc, char *argv[])`, and print `argv[1]`. What comes after the name of the image are the arguments: `ocre run --rm hello-world Ada`.
- **A smaller image:** add `target_compile_options(hello-world.wasm PRIVATE -Os)` after `add_executable()` in `CMakeLists.txt`. Then the image has 5 KB.

### With Docker or Podman

If you know Docker, you can also build the image with the [Containerfile](Containerfile). Then your computer needs neither CMake nor the compiler. The first stage compiles the program, with the official image of the WASI SDK. The second one begins with `scratch`, and has only the program, because a container of Ocre has no Linux in it.

With Docker, in the root of the Ocre SDK:

```sh
docker build --platform wasip1/wasm --provenance=false -t hello-world:wasm -f samples/hello-world/Containerfile samples/hello-world
docker save -o hello-world.tar hello-world:wasm
ocre load -t hello-world hello-world.tar
ocre run --rm hello-world
```

With Podman:

```sh
podman build --platform wasip1/wasm -t hello-world samples/hello-world
podman save --uncompressed --format oci-archive -o hello-world.tar hello-world
ocre load -t hello-world hello-world.tar
ocre run --rm hello-world
```

- `--platform wasip1/wasm` says that the image is for WebAssembly. Without it, it would be for Linux, and Ocre refuses it.
- `--provenance=false` leaves out a record about the build, which Ocre does not use.
- Docker needs the [containerd image store](https://docs.docker.com/engine/storage/containerd/). A new installation of Docker 29 uses it. The older image store refuses images that are not for Linux or Windows.
- A board needs more memory to load a compressed image. `--uncompressed` prevents this with Podman. For Docker, [this page](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#with-a-containerfile) has a command that does the same.

The CMake build is better for an image that you publish: the same source code always makes the same image, and [`ocre-image`](../../README.md#oci-images) checks what the image needs.
