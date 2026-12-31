# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""A container with the real tools for OCI images, for the tests of compatibility.

It has Podman with crun, skopeo, oras, wkg, cosign, containerd with a shim for WebAssembly, and two registries. The
tests of Ocre use it too. It needs Docker, and Python 3.12.
"""

import hashlib
import json
import pathlib
import subprocess

NAME = "ocre-image-compatibility"
IMAGE = "fedora:44"

PACKAGES = ("podman skopeo crun-wasm containerd docker-distribution httpd-tools wabt "
            "python3 openssl tar gzip diffutils procps-ng")

# zot knows which images refer to another one, such as its signatures. The registry of Docker does not, so there they
# have a tag. The last one is zot again, with a password.
REGISTRY = "127.0.0.1:5150"
OLD_REGISTRY = "127.0.0.1:5151"
PRIVATE_REGISTRY = "127.0.0.1:5152"

GITHUB = "https://github.com"

# The ones that Fedora does not have: the address, and the checksum for each architecture
TOOLS = {
    "cosign": (GITHUB + "/sigstore/cosign/releases/download/v3.1.7/cosign-linux-{go}", {
        "aarch64": "c84ae4e7cf6e53144927a255cc74f160d737d916332d2e78eec681ec33b90977",
        "x86_64": "51c91de4d1a42872db0067b48518175e8cb08f6c1d53c21bdc8cb1c552f53afe"}),
    "oras.tar.gz": (GITHUB + "/oras-project/oras/releases/download/v1.5.0/oras_1.5.0_linux_{go}.tar.gz", {
        "aarch64": "26a0cc897d9237b828c997b767d096798cdb46184183e20765d623edaf3eba95",
        "x86_64": "a3f9600ede822fa0eacc1160cb27243c1253f62cf2ddada7bebe203c551e6bb6"}),
    "shim.tar.gz": (GITHUB + "/containerd/runwasi/releases/download/containerd-shim-wasmtime%2Fv0.6.1/"
                    "containerd-shim-wasmtime-{arch}-linux-musl.tar.gz", {
                        "aarch64": "0ae922715dd484a923825fd4fa25052fe00f8769d29c236704f1f5638f735ae0",
                        "x86_64": "a9b1215ee670f11414c8fd8e970b52679085929c8ec73a0fe6ed9cf215cf9ba1"}),
    "wkg": (GITHUB + "/bytecodealliance/wasm-pkg-tools/releases/download/v0.16.4/wkg-{arch}-unknown-linux-gnu", {
        "aarch64": "5997117e3b8d4fb036af78a56859a5237ff06f384f6e8488e614d493c4e18f8a",
        "x86_64": "f62a6f909eac8d9a55bc58baa117625c52d00e9f2f763ab5b94868c722c5038e"}),
    "zot": (GITHUB + "/project-zot/zot/releases/download/v2.1.24/zot-linux-{go}-minimal", {
        "aarch64": "6cc1c498f04738ce36477a766cc10c6ceb91f643a94b8ad72e5723706d2962da",
        "x86_64": "915187d7bb0d122985e5225e06d652d2b6f995b45a18082e3da6f8f6a53fcc3b"}),
}

# Prints its arguments, each one with a zero at the end. It only needs what every engine for WASI has.
PROGRAM = """\
(module
  (import "wasi_snapshot_preview1" "args_sizes_get" (func $sizes (param i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "args_get" (func $args (param i32 i32) (result i32)))
  (import "wasi_snapshot_preview1" "fd_write" (func $write (param i32 i32 i32 i32) (result i32)))
  (memory (export "memory") 1)
  (func (export "_start")
    (drop (call $sizes (i32.const 0) (i32.const 8)))
    (i32.store (i32.const 4) (i32.const 1024))
    (drop (call $args (i32.const 16) (i32.const 1024)))
    (drop (call $write (i32.const 1) (i32.const 4) (i32.const 1) (i32.const 12)))))
"""

# What it prints after its own name, which is not the same everywhere
ARGUMENTS = "one 'two words'"
OUTPUT = "\0one\0two words\0"

CONTAINERFILE = """\
FROM scratch
COPY args.wasm /
COPY web /web
ENTRYPOINT ["/args.wasm"]
CMD ["one", "two words"]
"""

# Without the annotation, Podman only starts the images for wasi/wasm by itself
PODMAN_RUN = "podman run --rm --cgroups=disabled --annotation run.oci.handler=wasm"

COSIGN_OPTIONS = "--allow-http-registry --allow-insecure-registry"
# It needs --key
COSIGN_VERIFY_WITH = f"cosign verify {COSIGN_OPTIONS} --insecure-ignore-tlog=true"
COSIGN_VERIFY = f"{COSIGN_VERIFY_WITH} --key key.pub"
COSIGN_SIGN = (f"cosign sign --yes {COSIGN_OPTIONS} --key import-cosign.key --use-signing-config=false "
               "--tlog-upload=false")

USER, PASSWORD = "user", "a password"


def docker(*arguments):
    """A command of Docker on this computer. Returns its output."""
    result = subprocess.run(["docker", *map(str, arguments)], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, check=False)
    if result.returncode:
        raise AssertionError(f"docker {' '.join(map(str, arguments))}:\n{result.stdout}")
    return result.stdout


def remove(name=NAME):
    """The container, also if there is none. To register it before Tools() starts one, because this can fail later."""
    subprocess.run(["docker", "rm", "-f", "-v", name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)


class Tools:
    """The container. The directory /work in it has the program args.wasm, args.aot, which only looks like a compiled
    one, the directory web, a Containerfile, and the P-384 keys key.pem and key.pub, which cosign has as
    import-cosign.key. key-521.pem, key-521.pub and import-cosign-521.key are the same for P-521."""

    def __init__(self, directory, name=NAME, options=()):
        self.name = name
        self.remove()
        # crun and containerd need the rights to make containers
        docker("run", "-d", "--name", name, "--privileged", "-e", "STORAGE_DRIVER=vfs", "-e", "COSIGN_PASSWORD=",
               "-v", "/var/lib/containerd", "-w", "/work", *options, IMAGE, "sleep", "infinity")
        # containerd makes groups in the one of this container, which can then have no process of its own
        self.run("mkdir /sys/fs/cgroup/init && for i in $(cat /sys/fs/cgroup/cgroup.procs); do "
                 "echo $i > /sys/fs/cgroup/init/cgroup.procs; done 2> /dev/null; "
                 "sed 's/\\(^\\| \\)/ +/g' /sys/fs/cgroup/cgroup.controllers > /sys/fs/cgroup/cgroup.subtree_control")
        self.install(PACKAGES)
        self.download(pathlib.Path(directory))
        self.write_files()
        self.start()

    def run(self, command):
        """Run a command in /work. Returns what it prints."""
        return docker("exec", self.name, "sh", "-c", command)

    def fails(self, command):
        """The same for a command that has to fail"""
        return self.run(f"if ({command}) 2>&1; then echo 'This works'; exit 1; fi")

    def start_server(self, command, log):
        docker("exec", "-d", self.name, "sh", "-c", f"exec {command} > /work/{log}.txt 2>&1")

    def write(self, path, text):
        subprocess.run(["docker", "exec", "-i", self.name, "sh", "-c", f"cat > {path}"], input=text, text=True,
                       check=True)

    def remove(self):
        remove(self.name)

    def install(self, packages):
        # Sometimes, a mirror has a wrong file
        self.run("for i in 1 2 3; do dnf install -y --setopt=install_weak_deps=False "
                 f"{packages} && exit; dnf clean all; sleep 20; done; exit 1")

    def download(self, directory):
        """The files stay in the directory, so they are only downloaded once"""
        directory.mkdir(parents=True, exist_ok=True)
        machine = self.run("uname -m").strip()
        go = {"aarch64": "arm64", "x86_64": "amd64"}[machine]
        for name, (url, checksums) in TOOLS.items():
            path = directory / f"{checksums[machine][:16]}-{name}"
            if not path.exists():
                new = directory / f"{path.name}.new"
                subprocess.run(["curl", "-sSfL", "--retry", "5", "-o", str(new), url.format(go=go, arch=machine)],
                               check=True)
                digest = hashlib.sha256(new.read_bytes()).hexdigest()
                if digest != checksums[machine]:
                    raise AssertionError(f"{name} has the wrong checksum: {digest}")
                new.rename(path)
            docker("cp", path, f"{self.name}:/usr/local/bin/{name}")
        self.run("cd /usr/local/bin && tar xzf oras.tar.gz oras && tar xzf shim.tar.gz && chmod +x *")

    def write_files(self):
        self.write("args.wat", PROGRAM)
        self.write("Containerfile", CONTAINERFILE)
        self.run("wat2wasm args.wat && printf '\\0aot\\6\\0\\0\\0' > args.aot && mkdir web && echo Hello > web/index.html && "
                 "ln -s index.html web/start.html")
        for curve, suffix in (("P-384", ""), ("P-521", "-521")):
            self.run(f"openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:{curve} -out key{suffix}.pem && "
                     f"openssl pkey -in key{suffix}.pem -pubout -out key{suffix}.pub && "
                     f"cosign import-key-pair --key key{suffix}.pem --output-key-prefix import-cosign{suffix}")
        for registry in (REGISTRY, OLD_REGISTRY, PRIVATE_REGISTRY):
            self.run(f"printf '[[registry]]\\nlocation = \"{registry}\"\\ninsecure = true\\n' "
                     ">> /etc/containers/registries.conf.d/test.conf")

    def start(self):
        for name, registry in (("zot", REGISTRY), ("private", PRIVATE_REGISTRY)):
            address, port = registry.split(":")
            http = {"address": address, "port": port}
            if name == "private":
                self.run(f"htpasswd -bBc htpasswd {USER} '{PASSWORD}'")
                http["auth"] = {"htpasswd": {"path": "/work/htpasswd"}}
            self.write(f"{name}.json", json.dumps({
                "distSpecVersion": "1.1.1", "storage": {"rootDirectory": f"/work/storage-{name}"}, "http": http,
                "log": {"level": "error"}}))
            self.start_server(f"zot serve {name}.json", name)
        self.write("registry.yml", f"version: 0.1\nstorage:\n  filesystem:\n    rootdirectory: /work/storage-old\n"
                                   f"http:\n  addr: {OLD_REGISTRY}\n")
        self.start_server("registry serve registry.yml", "registry")
        self.start_server("containerd", "containerd")
        for registry in (REGISTRY, OLD_REGISTRY):
            self.wait_for_server(registry)
        self.run("for i in $(seq 30); do ctr version && exit; sleep 1; done; exit 1")

    def wait_for_server(self, address):
        self.run(f"curl -sSf --retry 30 --retry-delay 1 --retry-all-errors http://{address}/v2/")
