#!/usr/bin/env python3
# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""Sign the images of this repository, and give them the tags for the users.

Only the owner of the keys uses it. For your own images, use "ocre-image build --sign-key" or "ocre-image sign".

.github/workflows/images.yml builds the images, but it has no keys. So it only publishes them with the tag "main", for the
newest image of the branch main, or "X.Y.Z-candidate", for a release. This program gets the same files from the workflow,
and checks that GitHub has built them from main, or from the tag of the release. Then it signs them, and moves the tags
for the users: "edge", or "X.Y.Z", "X.Y" and "latest" for a release. They never have an image without the signatures.

The signatures are stored next to the image, which stays the same. So "main" and "edge" can be the same signed image.

If it stops in the middle, run it again.
"""

import argparse
import concurrent.futures
import getpass
import json
import os
import pathlib
import re
import subprocess
import sys
import tarfile
import tempfile

REPOSITORY = "project-ocre/ocre-sdk"
IMAGES = "ghcr.io/project-ocre/"
WORKFLOW = "images.yml"
OCRE_IMAGE = pathlib.Path(__file__).resolve().parent / "ocre-image"
KEYS = ("p384", "p521")
PASSWORD = "OCRE_IMAGE_KEY_PASSWORD"
HOST = IMAGES.partition("/")[0]
# skopeo and ocre-image look at the files of skopeo and Podman first, such as ~/.config/containers/auth.json, and then at
# the one of Docker. cosign only looks at them if Docker has no file. Without -u, "skopeo login" keeps an old login that
# is still valid, also if it cannot write packages.
LOGIN = (f"You need a login that can write packages: docker login -u USER {HOST}. If skopeo or Podman also has a login, "
         f"even an old one, it is used first. Then this is necessary too: skopeo login -u USER {HOST}")
VERSION = r"[0-9]+\.[0-9]+\.[0-9]+"


def run(*command, **options):
    """Returns the output, or None if it fails"""
    options = {"stdin": subprocess.DEVNULL, "stdout": subprocess.PIPE, "check": False, "text": True, **options}
    try:
        result = subprocess.run(list(map(str, command)), **options)
    except FileNotFoundError:
        sys.exit(f"Install the program '{command[0]}' first")
    return result.stdout if result.returncode == 0 else None


def need(message, *command, **options):
    """The reason comes from the program itself"""
    output = run(*command, **options)
    if output is None:
        sys.exit(message)
    return output


def for_all(function, items):
    with concurrent.futures.ThreadPoolExecutor(8) as threads:
        return dict(zip(items, threads.map(function, items)))


class Image:
    def __init__(self, path):
        self.path = path
        with tarfile.open(path) as archive:
            entry = json.load(archive.extractfile("index.json"))["manifests"][0]
        self.digest = entry["digest"]
        self.name, _, self.tag = entry["annotations"]["io.containerd.image.name"].rpartition(":")

    def __str__(self):
        return f"{self.name}@{self.digest}"


def download(directory, version):
    """Returns the images of the newest run that has passed, and its commit"""
    branch = f"v{version}" if version else "main"
    runs = json.loads(need("GitHub does not say what the workflow has built", "gh", "run", "list", "--repo", REPOSITORY,
                           "--workflow", WORKFLOW, "--branch", branch, "--event", "push", "--status", "success", "--limit",
                           "1", "--json", "databaseId,headSha"))
    if not runs:
        sys.exit(f"The workflow has not published the images of {branch}")
    need("Cannot get the images of the workflow. GitHub only keeps them for some time: if it is too long ago, run it again",
         "gh", "run", "download", runs[0]["databaseId"], "--repo", REPOSITORY, "--name", "images", "--dir", directory)
    images = [Image(path) for path in sorted(directory.glob("*.tar"))]
    if not images:
        sys.exit("The workflow has no images")
    return images, runs[0]["headSha"]


def check_origin(images, version, commit):
    """Everybody who can write to the registry can change an image there. But nobody else gets this from GitHub."""
    ref = f"refs/tags/v{version}" if version else "refs/heads/main"
    for image in images:
        if not image.name.startswith(IMAGES) or image.tag != (version or "edge"):
            sys.exit(f"{image.path.name} has a wrong name: {image.name}:{image.tag}")
    results = for_all(lambda image: run(
        "gh", "attestation", "verify", image.path, "--repo", REPOSITORY, "--source-ref", ref, "--source-digest", commit,
        "--signer-workflow", f"{REPOSITORY}/.github/workflows/{WORKFLOW}", "--deny-self-hosted-runners"), images)
    for image, result in results.items():
        if result is None:
            sys.exit(f"{image.name} is not from {ref} of {REPOSITORY}. Do not sign it")


def tags_of(image):
    """There is at least the one of the workflow"""
    return json.loads(need(f"The registry does not say which tags {image.name} has. {LOGIN}", "skopeo", "list-tags",
                           "--retry-times", "3", f"docker://{image.name}"))["Tags"]


def choose_tags(image, version):
    """A version never changes, and the correction of an older one does not become the newest one"""
    tags = tags_of(image)
    if not version:
        return ["edge"]
    if version in tags:
        digest = need(f"Cannot read {image.name}:{version}", "skopeo", "inspect", "--retry-times", "3", "--no-tags",
                      "--format", "{{.Digest}}", f"docker://{image.name}:{version}").strip()
        if digest != image.digest:
            sys.exit(f"{image.name}:{version} is already there, with other content")

    def number(text):
        return tuple(map(int, text.split(".")))
    others = [number(tag) for tag in tags if re.fullmatch(VERSION, tag)]
    result = [version]
    if all(other <= number(version) for other in others if other[:2] == number(version)[:2]):
        result.append(version.rpartition(".")[0])
    if all(other <= number(version) for other in others):
        result.append("latest")
    return result


def old_commit(images):
    """The one of the images that the users have now, or None"""
    output = run("skopeo", "inspect", "--config", f"docker://{images[0].name}:edge", stderr=subprocess.DEVNULL)
    labels = json.loads(output)["config"].get("Labels") if output else None
    return (labels or {}).get("org.opencontainers.image.revision")


def is_signed(image, public_keys):
    """Each key has to be enough alone, because a user can have only one of them"""
    return all(run("cosign", "verify", "--key", key, "--insecure-ignore-tlog=true", image, stderr=subprocess.DEVNULL)
               is not None for key in public_keys)


def ask_password(private, public):
    """Asks until it is the right one. Nothing prints it or writes it to a file."""
    expected = need(f"Cannot read {public}", "openssl", "pkey", "-pubin", "-in", public)
    while True:
        password = getpass.getpass(f"Password of {private}: ")
        environment = {**os.environ, PASSWORD: password}
        found = run("openssl", "pkey", "-in", private, "-passin", f"env:{PASSWORD}", "-pubout", env=environment,
                    stderr=subprocess.DEVNULL)
        if found == expected:
            return environment
        if found:
            sys.exit(f"{public} is not the public key of {private}")
        print("This is not the password")


def sign(images, private_keys, public_keys):
    # One key after the other, because each one has its own password
    for private, public in zip(private_keys, public_keys):
        need("The images are not signed", sys.executable, OCRE_IMAGE, "sign", "--sign-key", private,
             *(image.path for image in images), env=ask_password(private, public))


def push(image, name):
    need(f"{name} is not published. {LOGIN}", sys.executable, OCRE_IMAGE, "push", image.path, name)


def publish(version, keys, directory):
    private_keys = [keys / f"ocre-images-{key}.key" for key in KEYS]
    public_keys = [keys / f"ocre-images-{key}.pem" for key in KEYS]
    for path in private_keys + public_keys:
        if not path.is_file():
            sys.exit(f"There is no file {path}")

    images, commit = download(directory, version)
    check_origin(images, version, commit)
    tags = for_all(lambda image: choose_tags(image, version), images)
    for image in images:
        print(f"{image.name}: {', '.join(tags[image])}")
    print(f"\nGitHub has built these {len(images)} images from https://github.com/{REPOSITORY}/commit/{commit}")
    old = old_commit(images)
    if old and old != commit:
        print(f"What is new since the last ones: https://github.com/{REPOSITORY}/compare/{old}...{commit}")
    if input("Sign and publish them? [y/N] ").strip().lower() not in ("y", "yes"):
        sys.exit("Nothing has changed")

    # If this runs again, the images do not get more and more signatures. Ocre only looks at 8 of them.
    signed = for_all(lambda image: is_signed(image, public_keys), images)
    new = [image for image in images if not signed[image]]
    if new:
        sign(new, private_keys, public_keys)
    # First only the signatures, because the image is already there. This uses the digest and no tag: the workflow could
    # have published a newer image as "main" in the meantime.
    for_all(lambda image: push(image, str(image)), new)
    for image, result in for_all(lambda image: is_signed(image, public_keys), images).items():
        if not result:
            sys.exit(f"{image} does not have a valid signature of each key. Its tags have not changed. cosign uses the "
                     f"login of Docker. If this is an old one: docker login -u USER {HOST}")
    # The program could have waited for an answer or a password, and another version was published during this time
    if tags != for_all(lambda image: choose_tags(image, version), images) or not version and old != old_commit(images):
        sys.exit("Other images were published in the meantime. These ones are signed, but have no new tags. Run it again")
    # "latest" is the last one, and only changes when all the images of the version are there
    for position in range(3):
        for_all(lambda image: position < len(tags[image]) and push(image, f"{image.name}:{tags[image][position]}"),
                images)
    print(f"Published {len(images)} images, with the signatures of both keys")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", nargs="?", help="such as 0.9.0. Without it, the newest images of main become 'edge'")
    parser.add_argument("--keys", type=pathlib.Path, default=pathlib.Path.home() / "ocre-image-keys", metavar="DIRECTORY",
                        help="where ocre-images-p384.key, ocre-images-p521.key and the same names with .pem are. By "
                        "default ~/ocre-image-keys")
    options = parser.parse_args()
    if options.version and not re.fullmatch(VERSION, options.version):
        parser.error("the version has to be like 0.9.0")
    with tempfile.TemporaryDirectory() as directory:
        publish(options.version, options.keys, pathlib.Path(directory))


if __name__ == "__main__":
    main()
