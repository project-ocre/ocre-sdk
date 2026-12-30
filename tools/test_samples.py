#!/usr/bin/env python3
# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""Check the images of the samples and of the programs for tests, which the build of this repository makes.

Every image is read with skopeo. The ones that need nothing of Ocre also run in Podman with crun. It uses the container of
oci_tools.py, so it needs Docker.
"""

import argparse
import json
import pathlib
import re
import sys
import tempfile
import unittest

import oci_tools
from oci_tools import PODMAN_RUN, docker

ROOT = pathlib.Path(__file__).resolve().parent.parent
SAMPLE = "samples/hello-world"
BANNER = "powered by Ocre"

box = None
options = None


def find_images():
    """The full name of each image that the build has to make, from the list in CMakeLists.txt"""
    images = {}
    for directory in re.findall(r"(?m)^ocre_sample\((\S+)\)$", (ROOT / "CMakeLists.txt").read_text()):
        group, name = directory.split("/")[0], directory.split("/")[-1]
        images[name] = f"ghcr.io/project-ocre/{group}/{name}:{options.tag}"
    return images


def setUpModule():
    global box  # pylint: disable=global-statement
    box = oci_tools.Tools(options.downloads, name="ocre-samples-test")
    docker("cp", options.images, f"{box.name}:/work/images")
    box.run("mkdir samples")
    docker("cp", ROOT / SAMPLE, f"{box.name}:/work/samples")


def tearDownModule():
    if box and not options.keep:
        box.remove()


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
                self.assertEqual(options.tag, labels["org.opencontainers.image.version"])
                self.assertEqual("Apache-2.0", labels["org.opencontainers.image.licenses"])
                self.assertTrue(labels["org.opencontainers.image.source"])
                self.assertTrue(labels["org.opencontainers.image.description"])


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
    parser.add_argument("--downloads", default=ROOT / "build/oci-tools", help="where the tools are kept")
    parser.add_argument("--keep", action="store_true", help="do not remove the container")
    options = parser.parse_args()
    unittest.main(argv=[sys.argv[0], "-v", *options.tests])
