<!-- @copyright Copyright (c) contributors to Project Ocre,
which has been established as Project Ocre a Series of LF Projects, LLC

SPDX-License-Identifier: Apache-2.0 -->

# ocre-image

`ocre-image` builds OCI images from WebAssembly programs, and pushes them to a registry. This page is for anyone who already knows what to do, and looks for an option or an error. [Building images](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md) is the guide, with examples for each step.

**It is not a part of `ocre`.** It runs on the computer where you build images, with Linux, macOS or another system that has Python 3.12 or newer. It is one file in the [Ocre SDK](https://github.com/project-ocre/ocre-sdk), `tools/ocre-image`, and needs no Docker and no other packages. [Here](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#with-ocre-image) is how to get it. The packages and the firmware of Ocre do not have it.

## Synopsis

```
ocre-image COMMAND [OPTION...] [ARGUMENT...]
```

## Commands

| Command | What it does |
|---------|--------------|
| [`ocre-image build`](#ocre-image-build) | Makes a file with an image from a WebAssembly file, and can sign it |
| [`ocre-image sign`](#ocre-image-sign) | Adds signatures to the images of files |
| [`ocre-image store`](#ocre-image-store) | Writes the images of files into a working directory of Ocre |
| [`ocre-image push`](#ocre-image-push) | Sends the images of a file to a registry |
| [`ocre-image serve`](#ocre-image-serve) | Is a small registry for the other computers in the same network |

`ocre-image --help` shows the commands, and `ocre-image build --help` the options of one of them. The names of the options cannot be shortened.

### ocre-image build

Makes a tar file with an image, for `ocre load`, `ocre-image push`, Docker or Podman. It prints the digest of the image.

Usage: `ocre-image build -t NAME [-o FILE] [OPTION...] FILE [ARGUMENT...]`

`FILE` is the WebAssembly file. In the image, it is in the directory `/`, with the same name. Each `ARGUMENT` is a default argument of the program, which `ocre run` can replace. The options must come before `FILE`, because everything after it is for the program. A `--` between them is possible.

| Option | What it does |
|--------|--------------|
| `-t NAME`, `--tag NAME` | The [name](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#names) of the image. It is always necessary. Without a tag in it, the tag is `latest`. A digest is not possible |
| `-o FILE`, `--output FILE` | The file for the image. Without it, or with `-`, this is the standard output, but not a terminal. The digest then goes to the standard error. It cannot be a file that the image is made from |
| `--need NAME:NEED` | Something that the program [needs](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#needs), such as `led:/dev/led=pin,out,optional`. Each one has another name. At most 32 |
| `--memory SIZE` | The memory that the container needs, such as `512K` or `2M`. The same as `--need memory:memory=SIZE` |
| `--capability NAME` | A [capability](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#capabilities) that it needs. The same as `--need NAME:capability=NAME`. In the name of the need, everything except a-z and 0-9 is a `-`, as in `ocre-shared-heap` for `ocre:shared_heap`. Add `,optional` if the program also works without it |
| `--runtime ENGINE/INTERFACE` | The only [runtime engine](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#the-runtime-engine) that can run it, such as `wamr/wasip1`. Usually not necessary |
| `--platform PLATFORM[=FILE]` | The [platform](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#platform). The default is `wasip1/wasm`. The older names `wasi` and `wasm32` become `wasip1` and `wasm`. More than one makes an image for [several platforms](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#several-platforms): the ones with `=FILE` have their own program, and the others use the `FILE` at the end. If all of them have one, there is no `FILE` at the end, and no arguments |
| `-e NAME=VALUE`, `--env NAME=VALUE` | An environment variable. `ocre run -e` can replace it |
| `--volume PATH` | A directory where the program [writes](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#volumes) |
| `--file PATH=FILE` | Another file in the image, which the program can [only read](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#files-of-an-image). If `FILE` is a directory, this is everything in it. A link becomes the file where it leads. A link to another directory is only possible as `FILE` itself, and not inside of it |
| `--expose PORT` | A port of a server, such as `80` or `53/udp`. It is only information |
| `--title TEXT`, `--description TEXT`, `--version TEXT`, `--revision TEXT`, `--license TEXT`, `--source URL`, `--documentation URL` | Information for the user, in the usual [labels of OCI](https://github.com/opencontainers/image-spec/blob/main/annotations.md). The revision is the commit of the source code. The license is one of the names of SPDX, such as `Apache-2.0` |
| `--describe-needs` | Adds what the container needs to the description, in plain words, such as `Needs: a network in /net (To be a server on port 8000).` The text is made from the needs. It is for the web pages of registries, because many of them, such as the one of GitHub, only show the description |
| `--label NAME=VALUE` | Any other label. The name cannot begin with `org.project-ocre.` |
| `--compression none`, `--compression gzip` | If the layer is compressed. The default is `none`, because a board needs [more memory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#layers) for the other one |
| `--artifact` | Makes a [Wasm OCI Artifact](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#what-ocre-reads), for other programs that only read this format. It has no settings. So of the ones above, only `-t`, `-o`, `--platform`, `--title`, `--description`, `--version`, `--revision`, `--license`, `--source` and `--documentation` are possible, and the program has no arguments |
| `--from FILE.toml` | Reads the options [from a file](#options-in-a-file) |
| `--sign-key FILE` | [Signs](#signatures) the image with this private key, of the type ECDSA P-384 or P-521. With several of them, the image gets one signature of each key |
| `--sign-with PROGRAM` | The program that signs: `openssl`, which is the default, or `cosign`. With `cosign`, `--sign-key` can be everything that it accepts as a key |
| `--output-storage DIR` | Writes the image into the [directory `images`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/how-it-works/StateInformation.md#images) of Ocre, and not to a file. The builds of the firmware use it. It cannot be used together with `-o` |
| `--depfile FILE` | Also writes the names of all the files and directories that the image is made from, in the format of Make. It is for build systems, and needs `-o` |

These options can be used more than once: `--need`, `--capability`, `--platform`, `--env`, `--volume`, `--file`, `--expose`, `--label` and `--sign-key`.

If the image needs a protocol that is [experimental](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/vfs/protocols/README.md#names-are-a-promise), or if it only runs on some processors, there is a line that begins with `Note:` in the standard error. The image is still made.

The same options and files always make the same image, with the same digest. With `--compression gzip`, this also needs the same version of zlib. A signature is different each time, so the file with it is too, but not the digest of the image.

An image that is over one of the [limits of Ocre](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#limits) is not made. The limit for the files is the one on Linux, which is 4096 with the directories. If there are more than 256, which is the usual limit of a board, there is only a note.

#### Options in a file

The file of `--from` is in the format TOML. The guide has [an example](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#options-in-a-file).

| Name in the file | Value |
|------------------|-------|
| `program` | A text: the `FILE` at the end of the command |
| `arguments` | A list of texts: each `ARGUMENT` |
| `need`, `capability`, `platform`, `env`, `volume`, `file`, `expose`, `label` | A list of texts, in the same form as for the option |
| `sign-key` | A text, or a list of texts for several keys |
| `artifact`, `describe-needs` | `true` or `false` |
| The long name of any other option, without `--`, such as `tag` or `memory` | A text |

- Paths in it start in the directory of this file, and not in the current one. A `sign-key` with `://` or with `pkcs11:` at the start is an address, and not a path.
- An option in the command replaces the one in the file. If an option can be used more than once, both are used. The arguments of the program in the command replace all the ones in the file.
- The file says what the image is, and not where it goes. So `output`, `output-storage`, `depfile` and `from` are not possible in it.

### ocre-image sign

Adds signatures to all the images of files, for example to the ones of Docker or Podman, or on another computer than the one that has built them. The images do not change, and the signatures that they already have stay. For each image, it prints its digest.

Usage: `ocre-image sign --sign-key KEY [--sign-key KEY...] [--sign-with PROGRAM] FILE...`

Each `FILE` is as for [`ocre-image push`](#ocre-image-push), and is replaced. If one of the signatures cannot be made, all the files stay as they were. What is not a part of the OCI format is lost, such as the older format that `docker save` also writes into its files.

| Option | What it does |
|--------|--------------|
| `--sign-key FILE`, `--sign-with PROGRAM` | The same as for [`ocre-image build`](#ocre-image-build) |

### ocre-image store

Writes images into the directory `images` of a [working directory](https://github.com/project-ocre/ocre-runtime/blob/main/docs/how-it-works/StateInformation.md) of Ocre, in the same way as `ocre load`. The builds of the firmware use it, for the images that are already there when a device starts for the first time. For each image, it prints a line, such as `Stored hello:1.0`.

Usage: `ocre-image store [--platform PLATFORM] DIR FILE...`

`DIR` is the directory `images`. It is created if it does not exist. Each `FILE` is as for [`ocre-image push`](#ocre-image-push). An image that `ocre load` would refuse is refused here too, except that `ocre-image` does not know which processor and which runtime engine the device has.

Several commands can write into the same `DIR` at the same time. A compressed layer is stored without its compression, as on a board, so `ocre save` does not work for this image.

| Option | What it does |
|--------|--------------|
| `--platform PLATFORM` | The platform to store, if an image has several. The default is `wasip1/wasm` |

Do not use it while Ocre uses this directory.

### ocre-image push

Sends all the images of a file to a registry. For each one, it prints its name with the digest, such as `ghcr.io/user/hello:1.0@sha256:...`.

Usage: `ocre-image push [--plain-http] [-u USER --password-stdin] FILE [NAME...]`

`FILE` is a file of `ocre-image build`, `ocre save`, or another program that writes the image layout of OCI. Without a `NAME`, each image goes to the name that it has in the file. With it, the image goes to all these names, and the one in the file is not used. This is only possible if there is only one image in the file. Each name must begin with a registry.

| Option | What it does |
|--------|--------------|
| `--plain-http` | Uses http and not https. Without it, only `localhost` and the addresses that begin with `127.` use http |
| `-u USER`, `--user USER` | The user for the registry. Only together with `--password-stdin` |
| `--password-stdin` | Reads the password from the first line of the standard input. Only together with `-u` |

Without `-u`, it uses what `docker login` or `podman login` has saved. It takes the first of these [files](#files) that has a password for the registry. It also works if the password is in a program for passwords, such as the keychain of macOS (`credHelpers` and `credsStore`). [Log in to push](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#log-in-to-push) explains the ways.

What the registry already has is not sent again. If the image has signatures, they are sent too.

### ocre-image serve

Is a registry that can only be read, until you press Ctrl-C. It is for [tests with a board](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#a-registry-for-tests), without an account.

Usage: `ocre-image serve [--address ADDRESS] [--port PORT] FILE...`

Each `FILE` is as for [`ocre-image push`](#ocre-image-push). For each image, it prints the command that downloads it, with the address of this computer:

```text
ocre pull --plain-http 192.168.1.10:5000/user/hello:1.0
```

| Option | What it does |
|--------|--------------|
| `--address ADDRESS` | Only listens on this address of the computer. Without it, on all of them |
| `--port PORT` | The port. The default is 5000 |

There is no encryption and no password. Everybody in the network can download the images while it runs, but nobody can change them.

## Signatures

With a signature, people can check that an image comes from you, and that nobody has changed it. [Signed images](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/SignedImages.md) explains how Ocre uses this.

The type of the key is ECDSA P-384 or P-521. P-384 is the better choice if you have no reason for the other one: its signatures are smaller, and to check them is less work for a board. Keys of the type P-256 are not possible.

### Create a key and sign an image

You need the key only once. This asks for a new password:

```sh
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-384 -pkeyopt ec_param_enc:named_curve -aes256 -out release.key
openssl pkey -in release.key -pubout -out release.pem
```

`release.key` is the private key. Keep it secret, and keep a copy. `release.pem` is the public key, for everybody who uses your images. Without `ec_param_enc:named_curve`, the `openssl` of macOS makes a key that other programs cannot read.

Then build the image, and push it together with its signature:

```sh
ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar --sign-key release.key hello.wasm
ocre-image push hello.tar
```

The signature has the format of [cosign](https://github.com/sigstore/cosign) 3, so this also checks it:

```sh
cosign verify --key release.pem --insecure-ignore-tlog=true ghcr.io/user/hello:1.0
```

- **The private key stays private.** `ocre-image` does not read the file. It gives its name to `openssl`, which asks for the password.
- **To sign many images with one password,** use [`ocre-image sign`](#ocre-image-sign) with the variable [`OCRE_IMAGE_KEY_PASSWORD`](#environment). Otherwise, `openssl` asks for it once for each image.
- **With a key of the type P-521, `openssl` asks for the password twice.** The type decides which hash the signature needs, SHA-384 or SHA-512. A file with a password does not tell its type, so `ocre-image` first signs as for P-384, and only sees the type in the result.
- **A key of another type that has the same size,** such as `brainpoolP384r1`, looks the same in the result. `ocre-image` does not notice it, but `cosign` and Ocre refuse its public key.
- **After each change of the image,** sign it again: the signature is for the digest.

### Two keys

Each key makes a signature of its own, and each one is enough alone. This is useful to replace a key, or if some users can only check one of the types:

```sh
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-521 -pkeyopt ec_param_enc:named_curve -aes256 -out large.key
openssl pkey -in large.key -pubout -out large.pem
ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar --sign-key release.key --sign-key large.key hello.wasm
```

An image can have at most 8 signatures. In the [file with the options](#options-in-a-file), this is a list:

```toml
sign-key = ["release.key", "large.key"]
```

### With cosign

With `--sign-with cosign`, `--sign-key` can be everything that `cosign` accepts as a key, such as the address of a key in a cloud or on a USB device. For a file, `cosign` has its own format. `cosign generate-key-pair` only makes keys of the type P-256, so make the key with `openssl`, and import it. For a moment, this needs a file without a password:

```sh
(umask 077 && openssl pkey -in release.key -out plain.key)
cosign import-key-pair --key plain.key --output-key-prefix release-cosign
rm plain.key
ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar --sign-key release-cosign.key --sign-with cosign hello.wasm
```

`cosign` asks for a new password, and writes `release-cosign.key` and `release-cosign.pub`. The public key is the same as `release.pem`.

### Copies

`oras copy -r` copies an image together with all its signatures. `skopeo copy` leaves them out. `podman load` refuses a file with signatures: use `podman pull oci-archive:hello.tar:1.0` instead, with the tag at the end.

## Exit status

| Value | Meaning |
|-------|---------|
| 0 | The command succeeded |
| 1 | The command failed. There is one line that begins with `ocre-image:` in the standard error, with the reason |
| 2 | The command is not written correctly, for example an option does not exist. The usage is in the standard error |
| 130 | The user ended the command with Ctrl-C. This is also the normal end of `ocre-image serve` |

A script must not look at the text of the messages, because it can change in any version.

## Errors

These are the messages that need an explanation. The other ones say which value is wrong, and how it has to look. If the reason comes from the system, such as `No such file or directory`, the name of the file is before it.

### If ocre-image build fails

If something is not right, no file is written, and an older one with the same name stays as it is.

| Message | What to do |
|---------|------------|
| `The image needs a name: -t NAME` | Add `-t` |
| `The WebAssembly file is missing` | Write the file at the end, after the options |
| `--sign-key is empty` | In a script, a variable is probably not set. This is the same for some other options |
| `'hello.tar' is also a file for the image, so it cannot be the output` | Write the image, or the file of `--depfile`, to another place, outside of the directories of `--file` |
| `The image cannot be written to a terminal. Use -o FILE` | Do this, or use a pipe |
| `'...' is not a name for an image, such as ghcr.io/user/hello:1.0` | Check the [rules for names](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#names). For example, uppercase letters are only possible in the tag |
| `There is no 'docker.io/hello'. Its name is 'docker.io/library/hello'` | Use your own name in `docker.io`, such as `docker.io/user/hello` |
| `'hello.wasm' is a component (wasip2). Ocre runs modules: build it for wasip1` | Compile the program for `wasm32-wasip1` |
| `'hello' is a program for Linux, not WebAssembly`, or `'hello' is not a WebAssembly file` | Use the compiler of the [WASI SDK](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/WritingContainers.md#build-an-image) |
| `'hello.aot' is a compiled file (AOT), so its platform needs the processor: for example --platform wasip1/arm/v8m=hello.aot` | Give its [platform](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#aot) |
| `'hello.wasm' is WebAssembly, so its platform is wasip1/wasm and not wasip1/arm/v8m` | Correct the platform, or give the compiled file |
| `Nothing uses 'hello.wasm', because each --platform has a file` | Remove the file at the end, or the `=FILE` of one platform. Arguments for the program are only possible with a file at the end |
| `The need 'led' is not valid: ...` | Correct it. [This](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#the-labels-of-a-need) is how to write a need |
| `The need 'led' has something that Ocre does not know: ...` | Check the spelling. The rest of the message has the known protocols, or the words of this one |
| `There are two needs with the name 'log'` | Give each need another name. Only the [protocol](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md#several-needs-with-the-same-protocol) can be the same |
| `'Env' has 300 entries. The limit of Ocre is 256` | Use fewer of them. `Cmd` are the arguments of the program, and the other names are like the options |
| `With the directories, there are more than 4096 files. This is the limit of Ocre` | Put fewer files into the image, or several of them into one |
| `--env: 'MODE' is there twice` | Remove one of them. This is the same for `--volume`, `--file`, `--expose` and `--label` |
| `'org.project-ocre.x' belongs to Ocre. Use --need, --memory, --capability or --runtime` | These options write the labels of Ocre, and check the value |
| `The format of --artifact has no place for arguments, needs and other settings. Only ... are possible` | Make a normal image, without `--artifact` |
| `The format of --artifact cannot say what a compiled file (AOT) needs` | The same |
| `'hello.toml': there is no setting 'args'` | Check the [names](#options-in-a-file) |
| `SOURCE_DATE_EPOCH is not a number of seconds` | Correct this [variable](#environment), or remove it |
| `There is no program 'openssl', which has to sign the image` | Install it, or use `--sign-with cosign` |
| `'openssl' did not sign the image` | Its own message is in the lines before. Usually the password or the file of the key is wrong |
| `The key '...' cannot sign images. It has to be of the type ECDSA P-384 or P-521. ...` | Create one with the command in the message, or as [here](#create-a-key-and-sign-an-image). `cosign generate-key-pair` makes keys of the type P-256, which are not possible |
| `--sign-key: 'release.key' is there twice` | Remove one of them. It can also be in the file of `--from` |
| `The limit of Ocre is 8 signatures` | Use fewer keys. For `ocre-image sign`, the ones that the image already has count too |

These messages are the same for `ocre-image sign`.

### If ocre-image store fails

| Message | What to do |
|---------|------------|
| `hello:1.0 cannot be stored. ...` | The rest of the message is the reason, as `ocre load` would say it. Build the image again |
| `hello:1.0 cannot be stored. It has no program for the platform wasip1/wasm. Use --platform` | Do this, with the platform of the device |
| `'hello.tar' has an image without a name` | Build the image with `-t` |

The messages about the file are the ones of [`ocre-image push`](#if-ocre-image-push-fails).

### If ocre-image push fails

The images that were already sent stay in the registry. After you have corrected the reason, type the same command again.

| Message | What to do |
|---------|------------|
| `'hello:1.0' has no registry. Give the full name after the file, such as ghcr.io/user/hello:1.0` | Do this |
| `The image in 'hello.tar' has no name. Give it after the file` | The same |
| `'all.tar' has 2 images. Other names are only possible for one` | Push without names, or make one file for each image |
| `ghcr.io needs a login. Use 'docker login ghcr.io' or 'podman login ghcr.io', or give -u USER --password-stdin` | [Log in](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md#log-in-to-push) |
| `The login failed: ghcr.io answered ...` | The user or the password is wrong, or the token has expired |
| `The upload failed: ghcr.io answered ...` | With 401 or 403, the user cannot write there: check the name of the image, and if the token has the permission to write. For another number, the rest of the message has the reason of the registry |
| `The login for ghcr.io in '...' is an identity token, which ocre-image cannot use. ...` | Some registries, for example the one of Azure, give this to `docker login`. Create a password or a token for scripts there, and use it with `-u` and `--password-stdin` |
| `The login for ghcr.io in '...' cannot be read: ...` | The file is damaged, or the program for passwords has failed. Log in again |
| `-u USER and --password-stdin are only possible together` | Use both, or none of them |
| `Cannot connect to 192.168.1.10:5000: ...` | Check the network and the address. If the message says that the server has no encryption, use `--plain-http` |
| `ghcr.io gave an answer that is not valid: ...` | This is probably not a registry, or a proxy has answered |
| `ghcr.io wants to continue without encryption, at '...'` | The registry is not configured correctly. Nothing was sent there |
| `'hello.tar' is not a tar file with an image`, or `'hello.tar' has no index.json, so it is not an image in the OCI format` | Give a file of one of [these programs](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/Images.md#load-an-image-from-a-file), and not the `.wasm` file |
| `'hello.tar' is damaged: ...` | Make the file again |

### If ocre-image serve fails

| Message | What to do |
|---------|------------|
| `Cannot use the port 5000: ... Choose another one with --port` | Do this. On macOS, AirPlay uses the port 5000 |
| `The images have no names` | Build the image with `-t` |
| `Two images have the name user/hello:1.0` | The names are without the registry here. Serve one file after the other |

The messages about the file are the ones of [`ocre-image push`](#if-ocre-image-push-fails). If the device cannot connect, check the firewall of your computer.

## Environment

| Variable | What it is |
|----------|------------|
| `OCRE_IMAGE_KEY_PASSWORD` | The password of the `--sign-key`, for scripts. Without it, `openssl` asks for it. With several keys, it has to be the password of all of them. For `cosign`, the variable is `COSIGN_PASSWORD` |
| `SOURCE_DATE_EPOCH` | The time that is written in the image, in seconds since 1970. Without it, this is `1970-01-01`, so that the time does not change the digest |
| `REGISTRY_AUTH_FILE`, `XDG_RUNTIME_DIR`, `XDG_CONFIG_HOME`, `DOCKER_CONFIG` | Where the [files](#files) with the passwords are, as for Podman and Docker |
| `http_proxy`, `https_proxy`, `no_proxy` | The proxy for `ocre-image push`. It is never used for `localhost` and the addresses that begin with `127.` |
| `SSL_CERT_FILE` | A file with the certificates that are trusted for https, for example if your registry has its own certificate authority |

## Files

`ocre-image push` looks for the password in these files, in this order:

| Path | Who writes it |
|------|---------------|
| The one in `REGISTRY_AUTH_FILE` | `podman login` |
| `$XDG_RUNTIME_DIR/containers/auth.json` | `podman login` on Linux |
| `~/.config/containers/auth.json` | `podman login` on other systems |
| `~/.docker/config.json` | `docker login` |

It never writes to them. It does not use the passwords of [`ocre login`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/cli/ocre.md#ocre-login), which are for downloads.

## Examples

```sh
# Build an image, and run it on this computer
ocre-image build -t hello:1.0 -o hello.tar hello.wasm
ocre load hello.tar
ocre run --rm hello:1.0

# The same without a file
ocre-image build -t hello:1.0 hello.wasm | ocre load

# Push an image with two tags
ocre-image build -t ghcr.io/user/hello:1.0 -o hello.tar hello.wasm
ocre-image push hello.tar ghcr.io/user/hello:1.0 ghcr.io/user/hello:latest

# Give it to a board in the same network
ocre-image serve hello.tar

# Sign an image that Podman has built
podman save --format oci-archive -o hello.tar ghcr.io/user/hello:1.0
ocre-image sign --sign-key release.key hello.tar
ocre-image push hello.tar
```

## See also

- [Building images](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/BuildingImages.md), the guide, also with a Containerfile
- [Image format](https://github.com/project-ocre/ocre-runtime/blob/main/docs/containers/ImageFormat.md), with all the rules for needs and platforms
- [`ocre`](https://github.com/project-ocre/ocre-runtime/blob/main/docs/using/cli/ocre.md), the command that runs the images
