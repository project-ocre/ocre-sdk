# hello-world

Prints a banner, and ends. It needs nothing.

## Build

In the root of the repository:

```sh
cmake -B build
cmake --build build --target hello-world
ocre load -t hello-world build/images/hello-world.tar
```

## Run

This is the same on Linux and on a [board](../../README.md#on-a-board):

```sh
ocre run --rm hello-world
```

```
     _      _________  ___   ______________  ______  ____  __
    | | /| / / __/ _ )/ _ | / __/ __/ __/  |/  / _ )/ /\ \/ /
    | |/ |/ / _// _  / __ |_\ \_\ \/ _// /|_/ / _  / /__\  /
    |__/|__/___/____/_/ |_/___/___/___/_/  /_/____/____//_/
                                           powered by Ocre
```

## With Docker or Podman

If you know Docker, you can also build the image with the [Containerfile](Containerfile). Then your computer needs neither CMake nor the compiler. The first stage compiles the program, with the official image of the WASI SDK. The second one begins with `scratch`, and has only the program, because a container of Ocre has no Linux in it.

`--platform wasip1/wasm` says that the image is for WebAssembly. Without it, it would be for Linux, and Ocre refuses it.

With Podman, in the root of the repository:

```sh
podman build --platform wasip1/wasm -t hello-world samples/hello-world
podman save --uncompressed --format oci-archive -o hello-world.tar hello-world
ocre load -t hello-world hello-world.tar
ocre run --rm hello-world
```

With Docker:

```sh
docker build --platform wasip1/wasm --provenance=false -t hello-world:wasm -f samples/hello-world/Containerfile samples/hello-world
docker save -o hello-world.tar hello-world:wasm
ocre load -t hello-world hello-world.tar
ocre run --rm hello-world
```

- Docker needs the [containerd image store](https://docs.docker.com/engine/storage/containerd/). A new installation of Docker 29 uses it. The older image store refuses images that are not for Linux or Windows.
- `--provenance=false` leaves out a record about the build, which Ocre does not use.
- A board needs more memory to load a compressed image. `--uncompressed` prevents this with Podman. For Docker, [this page](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#with-a-containerfile) has a command that does the same.

The CMake build is better for an image that you publish: the same source code always makes the same image, and [`ocre-image`](../../README.md#oci-images) checks what the image needs.
