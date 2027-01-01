#!/usr/bin/env python3
# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""Check that the images of ocre-image work with the other tools and container engines.

Everything runs in a container of Docker, except Docker itself. Check oci_tools.py for the tools and their versions.
"""

import argparse
import contextlib
import json
import pathlib
import sys
import tempfile
import unittest

import oci_tools
from oci_tools import (ARGUMENTS, COSIGN_SIGN, COSIGN_VERIFY, COSIGN_VERIFY_WITH, OLD_REGISTRY, OUTPUT, PASSWORD,
                       PODMAN_RUN, PRIVATE_REGISTRY, REGISTRY, USER, docker)

TOOLS = pathlib.Path(__file__).resolve().parent

SIGN = "--sign-key key.pem --sign-key key-521.pem"

# Writes a file with the image of the second one, and the signatures of the first one, after a change
ALTER = """\
import base64
import importlib.machinery
import json
import sys

ocre_image = importlib.machinery.SourceFileLoader("ocre_image", "/usr/local/bin/ocre-image").load_module()
source, target = (ocre_image.Layout.read(path) for path in sys.argv[1:3])
old, new = (layout.images[0]["digest"][7:].encode() for layout in (source, target))
for entry in source.referrers:
    manifest = json.loads(source.blobs[entry["digest"]])
    bundle = json.loads(source.blobs[manifest["layers"][0]["digest"]])
    envelope = bundle["dsseEnvelope"]
    statement = base64.b64decode(envelope["payload"])
    signature = bytearray(base64.b64decode(envelope["signatures"][0]["sig"]))
    CHANGE
    envelope["payload"] = base64.b64encode(statement).decode()
    envelope["signatures"][0]["sig"] = base64.b64encode(signature).decode()
    manifest["layers"] = [target.add(ocre_image.BUNDLE, ocre_image.to_json(bundle))]
    manifest["subject"] = {key: target.images[0][key] for key in ("mediaType", "digest", "size")}
    target.add(ocre_image.EMPTY, b"{}")
    target.referrers.append(target.add(ocre_image.MANIFEST, ocre_image.to_json(manifest)))
with open(sys.argv[3], "wb") as file:
    file.write(target.to_bytes())
"""

box = None
options = None


def setUpModule():
    global box  # pylint: disable=global-statement
    if not options.keep:
        unittest.addModuleCleanup(oci_tools.remove)
    box = oci_tools.Tools(options.downloads)
    docker("cp", TOOLS / "ocre-image", f"{box.name}:/usr/local/bin/ocre-image")


class CompatibilityTest(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        # Each test has other names, so no program can have the image already
        self.name = f"{REGISTRY}/test/{self._testMethodName}:1"
        self.file = f"{self._testMethodName}.tar"

    def build(self, more="", name=None, arguments=ARGUMENTS):
        """Returns the digest"""
        return box.run(f"ocre-image build -t {name or self.name} -o {self.file} {more} args.wasm {arguments}").split()[-1]

    def push(self, more="", name=None):
        digest = self.build(more, name)
        box.run(f"ocre-image push {self.file}")
        return digest

    def check_program(self, command):
        self.assertIn(OUTPUT, box.run(command))

    def check_podman(self, name):
        self.check_program(f"{PODMAN_RUN} --pull never {name}")


class Podman(CompatibilityTest):
    """Podman with crun, which uses WasmEdge"""

    def test_pull(self):
        self.push()
        box.run(f"podman pull {self.name}")
        self.check_podman(self.name)

    def test_pull_gzip(self):
        self.push("--compression gzip")
        box.run(f"podman pull {self.name}")
        self.check_podman(self.name)

    def test_load(self):
        self.build()
        box.run(f"podman load -i {self.file}")
        self.check_podman(self.name)

    def test_file_with_signature(self):
        """'podman load' refuses a file with more than the image, and 'podman pull' does not"""
        self.build(SIGN)
        box.run(f"podman pull oci-archive:{self.file}:1")
        self.check_podman(self.name)

    def test_several_platforms(self):
        self.push("--platform wasip1/wasm --platform wasip1/arm/v8m=args.aot")
        box.run(f"podman pull --platform wasip1/wasm {self.name}")
        self.check_podman(self.name)

    def test_other_files(self):
        self.push("--file /web=web")
        box.run(f"podman pull {self.name}")
        files = box.run(f"podman create --name files {self.name} > /dev/null && podman export files | tar tv")
        self.addCleanup(box.run, "podman rm files")
        self.assertRegex(files, r"(?m)^-r\S+ .* web/index\.html$")
        # A link becomes the file
        self.assertRegex(files, r"(?m)^-r\S+ .* web/start\.html$")

    def test_settings(self):
        self.push("--env MODE=auto --label a=b --expose 80 --volume /data --version 1.2")
        box.run(f"podman pull {self.name}")
        config = json.loads(box.run(f"podman image inspect {self.name}"))[0]["Config"]
        self.assertIn("MODE=auto", config["Env"])
        self.assertEqual("b", config["Labels"]["a"])
        self.assertEqual("1.2", config["Labels"]["org.opencontainers.image.version"])
        self.assertEqual({"80/tcp": {}}, config["ExposedPorts"])
        self.assertEqual({"/data": {}}, config["Volumes"])
        self.assertEqual(["one", "two words"], config["Cmd"])


class Docker(CompatibilityTest):
    """Docker does not run WebAssembly without other programs, so this only reads and sends the images"""

    def load(self, more=""):
        self.build(more)
        with tempfile.TemporaryDirectory() as directory:
            docker("cp", f"{box.name}:/work/{self.file}", directory)
            docker("load", "-i", f"{directory}/{self.file}")
        image = json.loads(docker("image", "inspect", self.name))[0]
        docker("rmi", self.name)
        return image

    def test_load(self):
        for more in ("", "--compression gzip", SIGN):
            with self.subTest(more):
                image = self.load(more)
                self.assertEqual("wasip1", image["Os"])
                self.assertEqual("wasm", image["Architecture"])
                self.assertEqual(["/args.wasm"], image["Config"]["Entrypoint"])
                self.assertEqual(["one", "two words"], image["Config"]["Cmd"])

    def test_push_a_file_of_docker(self):
        """What 'docker save' writes can be sent with ocre-image. Before Docker 29, it has the older types of Docker, which
        zot refuses."""
        name = f"{OLD_REGISTRY}/test/docker-build:1"
        with tempfile.TemporaryDirectory() as directory:
            for file in ("args.wasm", "Containerfile", "web"):
                docker("cp", f"{box.name}:/work/{file}", directory)
            docker("build", "-q", "--platform", "wasip1/wasm", "--provenance=false", "-t", name, "-f",
                   f"{directory}/Containerfile", directory)
            self.addCleanup(docker, "rmi", name)
            docker("save", "-o", f"{directory}/docker.tar", name)
            docker("cp", f"{directory}/docker.tar", f"{box.name}:/work/docker.tar")
        box.run(f"ocre-image push docker.tar && podman pull --platform wasip1/wasm {name}")
        self.check_podman(name)


class Containerd(CompatibilityTest):
    """containerd, with the shim for wasmtime"""

    def check_run(self):
        self.addCleanup(box.run, f"ctr images rm {self.name}")
        self.check_program("ctr run --rm --snapshotter native --platform wasip1/wasm "
                           f"--runtime io.containerd.wasmtime.v1 {self.name} test")

    def test_pull(self):
        digest = self.push()
        box.run(f"ctr images pull --local --plain-http --snapshotter native --platform wasip1/wasm {self.name}")
        self.assertIn(digest, box.run(f"ctr images ls name=={self.name}"))
        self.check_run()

    def test_import(self):
        for more in ("", "--compression gzip", SIGN):
            with self.subTest(more):
                digest = self.build(more)
                box.run(f"ctr images import --local --snapshotter native --platform wasip1/wasm {self.file}")
                self.assertIn(digest, box.run(f"ctr images ls name=={self.name}"))
                self.check_run()


class OtherTools(CompatibilityTest):
    def test_skopeo(self):
        """Copy a file to a registry and back. The image stays the same."""
        for more in ("", "--compression gzip", SIGN):
            with self.subTest(more):
                digest = self.build(more)
                box.run(f"skopeo copy --preserve-digests oci-archive:{self.file}:1 docker://{self.name} && rm -f back.tar && "
                        f"skopeo copy --preserve-digests docker://{self.name} oci-archive:back.tar:1")
                self.assertEqual(digest, box.run(
                    f"skopeo inspect --override-os wasip1 --override-arch wasm --format '{{{{.Digest}}}}' "
                    f"docker://{self.name}").strip())
                self.assertIn(digest, box.run("tar xOf back.tar index.json"))

    def test_push_a_file_of_skopeo(self):
        digest = self.push()
        other = f"{REGISTRY}/test/skopeo-file:1"
        box.run(f"rm -f back.tar; skopeo copy --preserve-digests docker://{self.name} oci-archive:back.tar:1 && "
                f"ocre-image push back.tar {other}")
        self.assertEqual(digest, box.run(f"oras resolve --plain-http {other}").strip())

    def test_push_a_file_of_podman(self):
        box.run(f"podman build --platform wasip1/wasm -t {self.name} . && rm -f podman.tar && "
                f"podman save --format oci-archive -o podman.tar {self.name} && "
                f"ocre-image push podman.tar {self.name} && podman rmi -f {self.name} && podman pull {self.name}")
        self.check_podman(self.name)

    def test_oras(self):
        """A copy with everything that belongs to the image, from the file and from the registry"""
        digest = self.push(SIGN)
        for number, source in enumerate((f"--from-plain-http {self.name}", f"--from-oci-layout {self.file}:1")):
            with self.subTest(source):
                other = f"{REGISTRY}/test/oras-copy:{number}"
                box.run(f"oras copy -r --to-plain-http {source} {other}")
                self.assertEqual(digest, box.run(f"oras resolve --plain-http {other}").strip())
                for key in ("key.pub", "key-521.pub"):
                    box.run(f"{COSIGN_VERIFY_WITH} --key {key} {other}")

    def test_oras_platforms(self):
        self.push("--platform wasip1/wasm --platform wasip1/arm/v8m=args.aot")
        for platform in ("wasip1/wasm", "wasip1/arm/v8m"):
            config = json.loads(box.run(
                f"oras manifest fetch-config --plain-http --platform {platform} {self.name}"))
            self.assertEqual(platform.split("/"), [config[key] for key in ("os", "architecture", "variant")
                                                   if key in config])

    def test_artifact(self):
        """wkg and oras get the program back"""
        self.build("--artifact", arguments="")
        box.run(f"ocre-image push {self.file} && rm -rf wkg.wasm oras && "
                f"wkg oci pull --insecure {REGISTRY} {self.name} -o wkg.wasm && cmp args.wasm wkg.wasm && "
                f"oras pull --plain-http -o oras {self.name} && cmp args.wasm oras/args.wasm")


class Signatures(CompatibilityTest):
    KEYS = ("key.pub", "key-521.pub")
    # What cosign says
    NONE, WRONG_KEY, OTHER_IMAGE = ("no signatures found", "accepted signatures do not match threshold",
                                    "artifact digest does not match any digest in statement")

    def verify(self, name, key):
        """Returns what cosign prints. It only gets this key."""
        return box.run(f"{COSIGN_VERIFY_WITH} --key {key} {name}")

    def refuses(self, reason, name, key):
        self.assertIn(reason, box.fails(f"{COSIGN_VERIFY_WITH} --key {key} {name}"))

    def test_cosign_verifies(self):
        """Each signature alone, also with a registry that does not know what refers to an image"""
        for registry in (REGISTRY, OLD_REGISTRY):
            for more in (SIGN, "--sign-key import-cosign.key --sign-key import-cosign-521.key --sign-with cosign"):
                with self.subTest(registry=registry, more=more):
                    name = f"{registry}/test/{'cosign' if 'cosign' in more else 'openssl'}:1"
                    digest = self.push(more, name)
                    for key in self.KEYS:
                        self.assertIn(digest, self.verify(name, key))

    def test_one_key(self):
        """The other key is not accepted for it"""
        for private, right, wrong in (("key.pem", *self.KEYS), ("key-521.pem", *self.KEYS[::-1])):
            name = f"{REGISTRY}/test/only-{private}:1"
            digest = self.push(f"--sign-key {private}", name)
            self.assertIn(digest, self.verify(name, right))
            self.refuses(self.WRONG_KEY, name, wrong)

    def test_keys_of_cosign(self):
        """It only creates keys of the type P-256"""
        box.run("[ -f other.key ] || cosign generate-key-pair --output-key-prefix other")
        self.assertIn("It has to be of the type ECDSA P-384 or P-521", box.fails(
            f"ocre-image build -t {self.name} -o {self.file} --sign-key other.key --sign-with cosign args.wasm"))
        self.push(SIGN)
        self.refuses(self.WRONG_KEY, self.name, "other.pub")

    def test_altered(self):
        """The signatures of an image do not fit to another one, and a signature with another bit is not valid"""
        self.build(SIGN)
        box.run(f"ocre-image build -t {self.name} -o other.tar args.wasm other")
        for number, (reason, change) in enumerate((
                (self.OTHER_IMAGE, "pass"), (self.WRONG_KEY, "statement = statement.replace(old, new)"),
                (self.WRONG_KEY, "signature[-1] ^= 1"))):
            box.write("alter.py", ALTER.replace("CHANGE", change))
            name = f"{REGISTRY}/test/altered:{number}"
            box.run(f"python3 -B alter.py {self.file} other.tar altered.tar && ocre-image push altered.tar {name}")
            for key in self.KEYS:
                self.refuses(reason, name, key)
        # Without a change, the same way works
        box.write("alter.py", ALTER.replace("CHANGE", "pass"))
        box.run(f"python3 -B alter.py {self.file} {self.file} altered.tar && ocre-image push altered.tar {self.name}")
        for key in self.KEYS:
            self.verify(self.name, key)

    def test_sign_files(self):
        """Also the files of other programs. Each one goes to another place, because the signatures of an image stay there
        if it is pushed again, and the images of Podman and oras are the same."""
        self.push()
        for number, command in enumerate((
                f"ocre-image build -t {self.name} -o signed.tar args.wasm",
                f"podman build --platform wasip1/wasm -t {self.name} . && podman save --format oci-archive -o signed.tar "
                f"{self.name}",
                f"oras cp --from-plain-http --to-oci-layout {self.name} signed && tar cf signed.tar -C signed .")):
            with self.subTest(number):
                box.run(f"rm -rf signed signed.tar; {command}")
                digest = box.run(f"ocre-image sign {SIGN} signed.tar").strip()
                name = f"{REGISTRY}/test/sign-files-{number}:1"
                box.run(f"ocre-image push signed.tar {name}")
                self.assertEqual(digest, box.run(f"oras resolve --plain-http {name}").strip())
                for key in self.KEYS:
                    self.assertIn(digest, self.verify(name, key))

    def test_cosign_signs(self):
        """An image that was already in the registry, with one key after the other"""
        self.push()
        for key in self.KEYS:
            self.refuses(self.NONE, self.name, key)
        box.run(f"{COSIGN_SIGN} {self.name}")
        self.verify(self.name, self.KEYS[0])
        self.refuses(self.WRONG_KEY, self.name, self.KEYS[1])
        box.run(f"{COSIGN_SIGN.replace('import-cosign.key', 'import-cosign-521.key')} {self.name}")
        for key in self.KEYS:
            self.verify(self.name, key)

    def test_copies(self):
        """oras copies all the signatures. For skopeo, they are another image, and only with a registry that does not know
        what refers to an image."""
        for registry in (REGISTRY, OLD_REGISTRY):
            digest = self.push(SIGN, f"{registry}/test/original:1")
            box.run(f"oras copy -r --from-plain-http --to-plain-http {registry}/test/original:1 {registry}/test/by-oras:1")
            for key in self.KEYS:
                self.assertIn(digest, self.verify(f"{registry}/test/by-oras:1", key))
        copy = "skopeo copy --all --preserve-digests docker://{0}/test/original:{1} docker://{0}/test/by-skopeo:{1}"
        box.run(copy.format(OLD_REGISTRY, 1))
        for key in self.KEYS:
            self.refuses(self.NONE, f"{OLD_REGISTRY}/test/by-skopeo:1", key)
        box.run(copy.format(OLD_REGISTRY, digest.replace(":", "-")))
        for key in self.KEYS:
            self.assertIn(digest, self.verify(f"{OLD_REGISTRY}/test/by-skopeo:1", key))

    def test_like_our_images(self):
        """What .github/workflows/images.yml and tools/publish_images.py do: the image is in the registry before its
        signatures, and the tag for the users comes last"""
        name = f"{OLD_REGISTRY}/test/ours"
        box.run(f"ocre-image build -t {name}:edge -o ours.tar args.wasm && ocre-image push ours.tar {name}:main")
        self.refuses(self.NONE, f"{name}:main", self.KEYS[0])
        for number, key in enumerate(("key.pem", "key-521.pem")):
            box.run(f"openssl pkey -in {key} -aes256 -passout pass:secret{number} -out ours-{number}.key")
            box.run(f"OCRE_IMAGE_KEY_PASSWORD=secret{number} ocre-image sign --sign-key ours-{number}.key ours.tar")
        # Only with the digest. The tag "main" stays as it is, and then also leads to the signatures.
        digest = box.run(f"oras resolve --plain-http {name}:main").strip()
        box.run(f"ocre-image push ours.tar {name}@{digest}")
        self.assertIn(digest, box.run(f"ocre-image push ours.tar {name}:edge"))
        for key in self.KEYS:
            for tag in ("main", "edge"):
                self.assertIn(digest, self.verify(f"{name}:{tag}", key))


class Registries(CompatibilityTest):
    def test_registry_of_docker(self):
        name = f"{OLD_REGISTRY}/test/image:1"
        self.push(name=name)
        box.run(f"podman pull {name}")
        self.check_podman(name)

    def test_logins(self):
        """The logins that Podman, Docker and oras have saved, and the one of the command"""
        name = f"{PRIVATE_REGISTRY}/test/image:1"
        self.build(name=name)
        push = f"ocre-image push {self.file} {name}"
        box.run("rm -rf /root/.docker /run/user/0/containers /run/containers/0/auth.json")
        self.assertIn("password", box.fails(push))
        box.run(f"echo '{PASSWORD}' | {push.replace('push', f'push -u {USER} --password-stdin')}")
        # Docker is not in the container, and oras writes the same file
        for command, file in (("podman login --authfile /run/user/0/containers/auth.json", "podman"),
                              ("oras login --plain-http", "docker")):
            with self.subTest(file):
                box.run("rm -rf /root/.docker /run/user/0/containers; mkdir -p /run/user/0/containers")
                box.run(f"echo '{PASSWORD}' | {command} -u {USER} --password-stdin {PRIVATE_REGISTRY}")
                box.run(f"XDG_RUNTIME_DIR=/run/user/0 {push}")

    @contextlib.contextmanager
    def serve(self):
        box.start_server(f"ocre-image serve --address 127.0.0.1 --port 5160 {self.file}", "serve")
        try:
            box.wait_for_server("127.0.0.1:5160")
            yield "127.0.0.1:5160/test/served:1"
        finally:
            box.run("pkill -f 'ocre-image serve'")

    def test_serve(self):
        digest = self.build(SIGN, f"{REGISTRY}/test/served:1")
        with self.serve() as name:
            box.run(f"podman pull --tls-verify=false {name}")
            self.check_podman(name)
            box.run(f"rm -f back.tar; skopeo copy --preserve-digests --src-tls-verify=false docker://{name} "
                    "oci-archive:back.tar:1")
            self.assertIn(digest, box.run("tar xOf back.tar index.json"))
            self.assertEqual(digest, box.run(f"oras resolve --plain-http {name}").strip())
            box.run(f"{COSIGN_VERIFY} {name}")
            box.run(f"ctr images pull --local --plain-http --snapshotter native --platform wasip1/wasm {name}")
            self.addCleanup(box.run, f"ctr images rm {name}")

    def test_serve_artifact(self):
        self.build("--artifact", f"{REGISTRY}/test/served:1", arguments="")
        with self.serve() as name:
            box.run(f"rm -f wkg.wasm; wkg oci pull --insecure 127.0.0.1:5160 {name} -o wkg.wasm && "
                    "cmp args.wasm wkg.wasm")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tests", nargs="*", help="such as Podman or Podman.test_pull. By default all")
    parser.add_argument("--downloads", default=TOOLS.parent / "build/oci-tools", help="where the tools are kept")
    parser.add_argument("--keep", action="store_true", help="do not remove the container")
    options = parser.parse_args()
    unittest.main(argv=[sys.argv[0], "-v", *options.tests])
