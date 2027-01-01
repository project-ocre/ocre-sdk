#!/usr/bin/env python3
# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""Check the images of the samples and of the programs for tests, which the build of this repository makes.

Every image is read with skopeo, and has to need what is in the lists here. The ones that need nothing of Ocre also run in
Podman with crun. It uses the container of oci_tools.py, so it needs Docker.
"""

import argparse
import io
import json
import pathlib
import re
import sys
import tarfile
import tempfile
import unittest

import oci_tools
from oci_tools import PODMAN_RUN, docker

ROOT = pathlib.Path(__file__).resolve().parent.parent
SAMPLE = "samples/hello-world"
BANNER = "powered by Ocre"
SOURCE = "https://github.com/project-ocre/ocre-sdk"

# What each image needs, without the texts for the user. The ones that are not here need nothing
NEEDS = {
    "blink": ["/dev/led=pin,out,optional", "/dev/tick=timer"],
    "button": ["/dev/button=pin,edge"],
    "echo-server": ["/net=network,listen"],
    "filesystem": ["capability=filesystem"],
    "filesystem-full": ["capability=filesystem"],
    "log_mirror_forwarder": ["/log=directory,ro", "/net=network,connect,listen"],
    "modbus-client": ["/net=network,listen"],
    "ocre_api": ["/dev/bus=topics", "/dev/gpio/2/13/edge=topic,ro", "/dev/gpio/2/13/value=file,ro",
                 "/dev/gpio/led0/value=file", "/dev/timerfd=timerfd"],
    "ocre_api_led": ["/dev/gpio/led0=pin,out,optional", "/dev/timerfd=timerfd"],
    "ocre_api_publisher": ["/dev/bus/test.topic=topic,wo,optional", "/dev/timerfd=timerfd"],
    "ocre_api_subscriber": ["/dev/bus=topics,ro"],
    "ocre_api_timer": ["/dev/timerfd=timerfd"],
    "publisher": ["/dev/tick=timer", "/dev/topic=topic,wo"],
    "shared-filesystem-reader": ["/shared=directory,ro"],
    "shared-filesystem-writer": ["/shared=directory"],
    "socket": ["/net=network,optional"],
    "socket_threads": ["/net=network,optional"],
    "subscriber": ["/dev/bus=topics,ro"],
    "temperature-display": ["/dev/temperature=topic,ro"],
    "temperature-sensor": ["/dev/temperature=topic,wo", "/dev/tick=timer"],
    "timer": ["/dev/timerfd=timerfd"],
    "timerfd": ["/dev/timerfd=timerfd"],
    "timerfd_threads": ["/dev/timerfd=timerfd"],
    "webserver": ["/net=network,listen"],
    "webserver-complex": ["/net=network,listen"],
}

VOLUMES = {"shared-filesystem-writer": ["/shared"]}

PORTS = {
    "echo-server": ["8000/tcp"],
    "log_mirror_forwarder": ["8000/tcp"],
    "modbus-client": ["1502/tcp"],
    "webserver": ["8000/tcp"],
    "webserver-complex": ["8000/tcp"],
}

# The files besides the program, with the ones of this repository that they come from
FILES = {"log_mirror_forwarder": {"web/index.html": "samples/log_mirror_forwarder/web/index.html"}}

# Somebody presses a button once. Its contacts bounce then, and again when it is released. A pipe is in the place of the pin
BUTTON = """\
rm -rf button && mkdir button && mkfifo button/edge && echo 0 > button/value
{run} -v $PWD/button:/dev/button {name} > button.txt 2>&1 &
exec 3> button/edge
echo 1 > button/value; echo 1 >&3
for i in $(seq 100); do grep -q Pressed button.txt && break; sleep 0.1; done
# Longer than the time in which the program ignores everything
sleep 0.2
echo 0 > button/value; echo 1 >&3
sleep 0.2
exec 3>&-
wait
cat button.txt
"""

box = None
options = None


def find_images():
    """The full name of each image that the build has to make, from the list in CMakeLists.txt"""
    images = {}
    for directory in re.findall(r"(?m)^ocre_sample\((\S+)\)$", (ROOT / "CMakeLists.txt").read_text()):
        group, name = directory.split("/")[0], directory.split("/")[-1]
        images[name] = f"ghcr.io/project-ocre/{group}/{name}:{options.tag}"
    return images


def find_page(name):
    """The page of an image: the one in its directory, or for several images together, the next one above it"""
    directory = re.search(rf"(?m)^ocre_sample\((\S+/{re.escape(name)})\)$", (ROOT / "CMakeLists.txt").read_text())[1]
    page = next(path / "README.md" for path in (ROOT / directory, *(ROOT / directory).parents)
                if (path / "README.md").exists())
    return page.relative_to(ROOT).as_posix()


def setUpModule():
    global box  # pylint: disable=global-statement
    name = "ocre-samples-test"
    if not options.keep:
        unittest.addModuleCleanup(oci_tools.remove, name)
    box = oci_tools.Tools(options.downloads, name=name)
    docker("cp", options.images, f"{box.name}:/work/images")
    box.run("mkdir samples")
    docker("cp", ROOT / SAMPLE, f"{box.name}:/work/samples")


def read_blob(image, digest):
    return image.extractfile("blobs/" + digest.replace(":", "/")).read()


def read_manifest(name):
    with tarfile.open(options.images / f"{name}.tar") as image:
        index = json.load(image.extractfile("index.json"))
        return json.loads(read_blob(image, index["manifests"][0]["digest"]))


def read_files(name):
    """The files in all the layers of an image, with their content"""
    files = {}
    with tarfile.open(options.images / f"{name}.tar") as image:
        for layer in read_manifest(name)["layers"]:
            with tarfile.open(fileobj=io.BytesIO(read_blob(image, layer["digest"]))) as content:
                files.update({entry.name.lstrip("./"): content.extractfile(entry).read()
                              for entry in content if entry.isfile()})
    return files


class Images(unittest.TestCase):
    def test_every_image(self):
        images = find_images()
        self.assertEqual(sorted(images), sorted(path.stem for path in options.images.glob("*.tar")))
        for name, full_name in images.items():
            with self.subTest(name):
                self.assertIn(full_name, box.run(f"tar xOf images/{name}.tar index.json"))
                config = json.loads(box.run("skopeo inspect --config --override-os wasip1 --override-arch wasm "
                                            f"oci-archive:images/{name}.tar"))
                self.assertEqual(["wasip1", "wasm"], [config["os"], config["architecture"]])
                self.assertEqual([f"/{name}.wasm"], config["config"]["Entrypoint"])
                labels = config["config"]["Labels"]
                page = find_page(name)
                self.assertEqual(options.tag, labels["org.opencontainers.image.version"])
                # The one of the library Mongoose, if the program has it
                has_mongoose = (ROOT / page).with_name("mongoose.c").exists()
                license_name = "GPL-2.0-only" if has_mongoose else "Apache-2.0"
                self.assertEqual(license_name, labels["org.opencontainers.image.licenses"])
                self.assertEqual(SOURCE, labels["org.opencontainers.image.source"])
                self.assertEqual(name, labels["org.opencontainers.image.title"])
                self.assertEqual(options.revision, labels.get("org.opencontainers.image.revision"))
                self.assertEqual(f"{SOURCE}/blob/{options.revision or 'main'}/{page}",
                                 labels["org.opencontainers.image.documentation"])
                self.assertIn(name, (ROOT / page).read_text())
                needs = [value.split(",about=")[0] for label, value in labels.items()
                         if label.startswith("org.project-ocre.need.")]
                self.assertEqual(NEEDS.get(name, []), sorted(needs))
                description = labels["org.opencontainers.image.description"]
                self.assertIn(". Needs: ", description)
                for need in needs:
                    what, _, words = need.partition("=")
                    # The path of a file, or the name of a capability
                    self.assertIn(what if what.startswith("/") else words, description.partition(". Needs: ")[2])
                # The limit of GitHub
                self.assertLessEqual(len(description), 512)
                # The same is in the annotations of the manifest, where some registries look for it
                annotations = read_manifest(name)["annotations"]
                self.assertEqual({label: value for label, value in labels.items()
                                  if label.startswith("org.opencontainers.image.")}, annotations)
                self.assertEqual(VOLUMES.get(name, []), sorted(config["config"].get("Volumes", {})))
                self.assertEqual(PORTS.get(name, []), sorted(config["config"].get("ExposedPorts", {})))
                files = read_files(name)
                self.assertEqual(b"\0asm", files.pop(f"{name}.wasm")[:4])
                expected = dict(FILES.get(name, {}))
                if has_mongoose:
                    expected["LICENSE"] = "LICENSES/GPL-2.0-only.txt"
                self.assertEqual({path: (ROOT / source).read_bytes() for path, source in expected.items()}, files)


class Podman(unittest.TestCase):
    def load(self, name):
        box.run(f"podman load -i images/{name}.tar")
        return find_images()[name]

    def run_image(self, name, arguments="", more=""):
        return box.run(f"{PODMAN_RUN} --pull never {more} {self.load(name)} {arguments}")

    def test_hello_world(self):
        self.assertIn(BANNER, self.run_image("hello-world"))

    def test_arguments(self):
        output = self.run_image("print_args", "one 'two words'", "-e MODE=auto")
        self.assertIn("argv[1]=one\nargv[2]=two words\n", output)
        self.assertIn("=MODE=auto\n", output)

    def test_input(self):
        name = self.load("cat")
        self.assertIn("a line of text", box.run(f"echo 'a line of text' | {PODMAN_RUN} -i --pull never {name}"))

    def test_button(self):
        box.write("button.sh", BUTTON.format(run=f"{PODMAN_RUN} --pull never", name=self.load("button")))
        self.assertEqual(["Pressed: 1"], re.findall("Pressed.*", box.run("timeout 60 sh button.sh")))

    def test_directory(self):
        box.run("mkdir -p shared")
        self.run_image("shared-filesystem-writer", more="-v /work/shared:/shared")
        self.assertIn("Hello World", self.run_image("shared-filesystem-reader", more="-v /work/shared:/shared"))


class Containerfile(unittest.TestCase):
    """The commands are the ones of the README.md of the sample"""

    def test_podman(self):
        box.run(f"podman build --platform wasip1/wasm -t hello-world {SAMPLE} && "
                "podman save --uncompressed --format oci-archive -o podman.tar hello-world")
        self.assertIn(BANNER, box.run(f"{PODMAN_RUN} --pull never localhost/hello-world"))

    def test_docker(self):
        name = "ocre-samples-test/hello-world:wasm"
        docker("build", "--platform", "wasip1/wasm", "--provenance=false", "-t", name, "-f",
               ROOT / SAMPLE / "Containerfile", ROOT / SAMPLE)
        self.addCleanup(docker, "rmi", name)
        with tempfile.TemporaryDirectory() as directory:
            docker("save", "-o", f"{directory}/docker.tar", name)
            docker("cp", f"{directory}/docker.tar", f"{box.name}:/work/docker.tar")
        box.run("podman load -i docker.tar")
        self.assertIn(BANNER, box.run(f"{PODMAN_RUN} --pull never docker.io/{name}"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tests", nargs="*", help="such as Podman or Podman.test_directory. By default all")
    parser.add_argument("--images", type=pathlib.Path, default=ROOT / "build/images", help="where the images are")
    parser.add_argument("--tag", default="latest", help="the one of OCRE_IMAGE_TAG")
    parser.add_argument("--revision", help="the one of OCRE_IMAGE_REVISION, if there was one")
    parser.add_argument("--downloads", default=ROOT / "build/oci-tools", help="where the tools are kept")
    parser.add_argument("--keep", action="store_true", help="do not remove the container")
    options = parser.parse_args()
    unittest.main(argv=[sys.argv[0], "-v", *options.tests])
