#!/usr/bin/env python3
# @copyright Copyright (c) contributors to Project Ocre,
# which has been established as Project Ocre a Series of LF Projects, LLC
#
# SPDX-License-Identifier: Apache-2.0

"""Tests of ocre-image. They need no internet: the registries are in this process."""

import base64
import contextlib
import gzip
import hashlib
import http.server
import importlib.machinery
import importlib.util
import io
import json
import os
import pathlib
import re
import shutil
import socket
import struct
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import unittest
import unittest.mock
import urllib.error
import urllib.parse
import urllib.request

TOOLS = pathlib.Path(__file__).resolve().parent
PROGRAM = TOOLS / "ocre-image"
WASM = b"\0asm\1\0\0\0"
AOT = b"\0aot\6\0\0\0"
WASI_SDK = pathlib.Path(os.environ.get("WASI_SDK_PATH", "/opt/wasi-sdk"))

loader = importlib.machinery.SourceFileLoader("ocre_image", str(PROGRAM))
sys.dont_write_bytecode = True
ocre_image = importlib.util.module_from_spec(importlib.util.spec_from_loader("ocre_image", loader))
loader.exec_module(ocre_image)


def read_cases(name):
    """The fields of each line. They are bytes, because some are not valid UTF-8 on purpose."""
    for number, line in enumerate((TOOLS / name).read_text().split("\n"), 1):
        if line and not line.startswith("#"):
            fields = [urllib.parse.unquote_to_bytes(field) for field in line.split("\t")]
            # As Python gives the arguments of a program
            yield number, [os.fsdecode(field) for field in fields]


class Cases(unittest.TestCase):
    """The lists that the tests of Ocre use too"""

    def test_needs(self):
        results = set()
        for number, (result, name, value, *parsed) in read_cases("needs.txt"):
            with self.subTest(line=number):
                results.add(result)
                if result == "error":
                    with self.assertRaises(ocre_image.ImageError):
                        ocre_image.parse_need(name, value)
                    continue
                need = ocre_image.parse_need(name, value)
                if result == "none":
                    self.assertIsNone(need)
                    continue
                self.assertEqual(need.known, result == "ok")
                text = "|".join((need.kind, need.subject, need.protocol or "", " ".join(need.words),
                                 "optional" if need.optional else "required", need.about or ""))
                self.assertEqual(text, parsed[0])
        self.assertEqual(results, {"ok", "newer", "none", "error"})

    def test_references(self):
        for number, (result, name, *parsed) in read_cases("references.txt"):
            with self.subTest(line=number):
                if result == "error":
                    with self.assertRaises(ocre_image.ImageError):
                        ocre_image.parse_reference(name)
                    continue
                reference = ocre_image.parse_reference(name)
                self.assertEqual("|".join(field or "" for field in reference), parsed[0])
                self.assertEqual(ocre_image.parse_reference(ocre_image.format_reference(reference)), reference)


class Image:
    """What another program would see in the file"""

    def __init__(self, data):
        self.files = {}
        with tarfile.open(fileobj=io.BytesIO(data)) as archive:
            self.members = archive.getmembers()
            for member in self.members:
                self.files[member.name] = archive.extractfile(member).read()
        self.names = [member.name for member in self.members]
        for name, content in self.files.items():
            if name.startswith("blobs/"):
                assert name == "blobs/sha256/" + hashlib.sha256(content).hexdigest()
        self.top, *self.signatures = json.loads(self.files["index.json"])["manifests"]

    def blob(self, descriptor):
        content = self.files["blobs/sha256/" + descriptor["digest"][7:]]
        assert len(content) == descriptor["size"]
        return content

    def json(self, descriptor):
        return json.loads(self.blob(descriptor))

    @property
    def manifest(self):
        return self.json(self.top)

    @property
    def config(self):
        return self.json(self.manifest["config"])

    @property
    def layer(self):
        return self.blob(self.manifest["layers"][0])


class Test(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)
        self.wasm = self.write("hello.wasm", WASM + b"program")
        self.aot = self.write("hello.aot", AOT + b"compiled")
        self.environment = {"PATH": os.environ["PATH"], "HOME": directory.name}

    def write(self, name, data):
        path = self.directory / name
        path.write_bytes(data)
        return str(path)

    def run_tool(self, *arguments, **options):
        """Runs it as the user does"""
        return subprocess.run([sys.executable, str(PROGRAM), *arguments], stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, env=self.environment, **options)

    def fails(self, message, *arguments, **options):
        result = self.run_tool(*arguments, **options)
        self.assertEqual(result.returncode, 1, result)
        self.assertEqual(result.stdout, b"")
        text = result.stderr.decode()
        self.assertTrue(text.startswith("ocre-image: "), text)
        self.assertEqual(text.count("\n"), 1, text)
        self.assertIn(message, text)

    def build(self, *arguments):
        """Without a file, it is the image in the standard output"""
        result = self.run_tool("build", *arguments)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result

    def image(self, *arguments):
        return Image(self.build("-t", "ghcr.io/user/hello:1.0", *arguments).stdout)

    def assertSigned(self, image, key=None, position=0):
        """Another program checks it, with the hash that cosign uses for this key"""
        entry = image.signatures[position]
        self.assertEqual(entry["artifactType"], ocre_image.BUNDLE)
        manifest = image.json(entry)
        self.assertEqual(manifest["artifactType"], ocre_image.BUNDLE)
        self.assertEqual(manifest["subject"], {key: image.top[key] for key in ("mediaType", "digest", "size")})
        self.assertEqual(image.blob(manifest["config"]), b"{}")
        bundle = image.json(manifest["layers"][0])["dsseEnvelope"]
        payload = base64.b64decode(bundle["payload"])
        statement = json.loads(payload)
        self.assertEqual(statement["subject"], [{"digest": {"sha256": image.top["digest"][7:]}}])
        self.assertEqual(statement["predicateType"], "https://sigstore.dev/cosign/sign/v1")
        kind = bundle["payloadType"]
        data = self.write("signed", f"DSSEv1 {len(kind)} {kind} {len(payload)} ".encode() + payload)
        public = pathlib.Path(key or self.key).with_suffix(".pem")
        text = subprocess.run(["openssl", "pkey", "-pubin", "-in", public, "-noout", "-text"], check=True,
                              stdout=subprocess.PIPE).stdout
        signature = self.write("signature", base64.b64decode(bundle["signatures"][0]["sig"]))
        subprocess.run(["openssl", "dgst", "-sha512" if b"P-521" in text else "-sha384", "-verify", public,
                        "-signature", signature, data], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)


class Build(Test):
    ALL = ("--env", "MODE=auto", "-e", "TEXT=a\n\"b\" \u00e4=c", "--need", "led:/dev/led=pin,out,optional",
           "--need", "server:/dev/server=connection,about=Where\\, exactly", "--capability", "filesystem,optional",
           "--capability", "ocre:shared_heap", "--memory", "2M", "--runtime", "wamr/wasip1", "--volume", "/data/",
           "--expose", "80", "--expose", "53/udp", "--label", "com.example.a=b=c", "--version", "1.0", "--license",
           "Apache-2.0", "--source", "https://example.com/hello", "--description", "Says hello")

    def test_minimal(self):
        image = self.image(self.wasm)
        blobs = ["blobs/sha256/" + item["digest"][7:] for item in (
            image.top, image.manifest["config"], image.manifest["layers"][0])]
        # The large file is the last one
        self.assertEqual(image.names, ["index.json", "oci-layout", *blobs])
        self.assertEqual(json.loads(image.files["oci-layout"]), {"imageLayoutVersion": "1.0.0"})
        self.assertEqual(image.top["annotations"], {
            "io.containerd.image.name": "ghcr.io/user/hello:1.0", "org.opencontainers.image.ref.name": "1.0"})
        self.assertEqual(image.top["platform"], {"os": "wasip1", "architecture": "wasm"})
        self.assertEqual(image.top["mediaType"], "application/vnd.oci.image.manifest.v1+json")
        self.assertEqual(image.manifest["schemaVersion"], 2)
        self.assertEqual(image.manifest["config"]["mediaType"], "application/vnd.oci.image.config.v1+json")
        self.assertEqual(image.manifest["layers"][0]["mediaType"], "application/vnd.oci.image.layer.v1.tar")
        self.assertNotIn("annotations", image.manifest)
        self.assertEqual(image.config, {
            "created": "1970-01-01T00:00:00Z", "os": "wasip1", "architecture": "wasm",
            "config": {"Entrypoint": ["/hello.wasm"], "WorkingDir": "/"},
            "rootfs": {"type": "layers", "diff_ids": [image.manifest["layers"][0]["digest"]]}})
        with tarfile.open(fileobj=io.BytesIO(image.layer)) as layer:
            member, = layer.getmembers()
            self.assertEqual((member.name, member.mode, member.mtime, member.uid, member.gid),
                             ("hello.wasm", 0o755, 0, 0, 0))
            self.assertEqual(layer.extractfile(member).read(), WASM + b"program")

    def test_same_bytes(self):
        """In each run, and in each version of Python"""
        images = {self.build("-t", "hello:1.0", *self.ALL, self.wasm, "--port", "80").stdout for _ in range(3)}
        self.assertEqual(len(images), 1)
        self.assertEqual(hashlib.sha256(images.pop()).hexdigest(),
                         "b9ce8392e9e157cda91b76816455f73e8992fd7af1441a90e60319f32b6833d6")

    def test_all_options(self):
        image = self.image(*self.ALL, self.wasm, "--port", "80", "--env", "x", "")
        annotations = {
            "org.opencontainers.image.version": "1.0", "org.opencontainers.image.licenses": "Apache-2.0",
            "org.opencontainers.image.source": "https://example.com/hello",
            "org.opencontainers.image.description": "Says hello"}
        self.assertEqual(image.manifest["annotations"], annotations)
        self.assertEqual(image.config["config"], {
            "Entrypoint": ["/hello.wasm"], "Cmd": ["--port", "80", "--env", "x", ""], "WorkingDir": "/",
            "Env": ["MODE=auto", "TEXT=a\n\"b\" \u00e4=c"], "Volumes": {"/data": {}},
            "ExposedPorts": {"80/tcp": {}, "53/udp": {}},
            "Labels": {
                **annotations, "com.example.a": "b=c", "org.project-ocre.runtime": "wamr/wasip1",
                "org.project-ocre.need.led": "/dev/led=pin,out,optional",
                "org.project-ocre.need.server": "/dev/server=connection,about=Where\\, exactly",
                "org.project-ocre.need.filesystem": "capability=filesystem,optional",
                "org.project-ocre.need.ocre-shared-heap": "capability=ocre:shared_heap",
                "org.project-ocre.need.memory": "memory=2M"}})

    def test_information(self):
        """For people, as annotations of the manifest and labels of the config"""
        values = {"title": "Hello", "revision": "0123abc", "documentation": "https://example.com/hello.md"}
        options = [word for name, value in values.items() for word in (f"--{name}", value)]
        self.assertEqual(options[::2], ["--title", "--revision", "--documentation"])
        expected = {"org.opencontainers.image." + name: value for name, value in values.items()}
        image = self.image(*options, self.wasm)
        self.assertEqual(image.manifest["annotations"], expected)
        self.assertEqual(image.config["config"]["Labels"], expected)
        self.assertEqual(self.image("--artifact", *options, self.wasm).manifest["annotations"], expected)
        path = self.write("a.toml", "".join(f'{name} = "{value}"\n' for name, value in values.items()).encode())
        self.assertEqual(self.image("--from", path, self.wasm).files, image.files)

    def test_describe_needs(self):
        """In the annotation too, because this is what a web page shows"""
        def describe(*options, text="Says hello."):
            image = self.image("--describe-needs", *(["--description", text] if text else []), *options, self.wasm)
            result = image.manifest["annotations"]["org.opencontainers.image.description"]
            self.assertEqual(image.config["config"]["Labels"]["org.opencontainers.image.description"], result)
            return result

        self.assertEqual(describe(), "Says hello. Needs: nothing.")
        self.assertEqual(describe(text="Says hello"), "Says hello. Needs: nothing.")
        self.assertEqual(describe("--memory", "2M", text=None), "Needs: 2 MB of memory.")
        self.assertEqual(
            describe("--need", "net:/net=network,listen,about=To be a server\\, on port 80", "--need",
                     "led:/dev/led=pin,out,optional", "--need", "key:env=KEY", "--need", "v:ocre=0.9.0", "--need",
                     "camera:/dev/camera=com.example.camera", "--capability", "filesystem,optional", "--memory", "1500"),
            "Says hello. Needs: a network in /net (To be a server, on port 80); the environment variable KEY; Ocre 0.9.0 or "
            "newer; com.example.camera in /dev/camera; 1500 bytes of memory. Can also use: a pin in /dev/led; the "
            "capability filesystem.")
        # Without the option, the text is the one of the user
        self.assertEqual(self.image("--description", "Says hello", "--memory", "2M", self.wasm)
                         .manifest["annotations"]["org.opencontainers.image.description"], "Says hello")
        path = self.write("a.toml", b'describe-needs = true\ndescription = "Hi"')
        self.assertEqual(self.image("--from", path, self.wasm).manifest["annotations"]
                         ["org.opencontainers.image.description"], "Hi. Needs: nothing.")
        # A new protocol needs a text
        self.assertEqual(ocre_image.THINGS.keys(), ocre_image.PROTOCOLS.keys())

    def test_every_option_is_used(self):
        """A new option needs a test"""
        text = self.run_tool("build", "--help").stdout.decode()
        source = pathlib.Path(__file__).read_text()
        options = re.findall(r"^  (?:(-\w), )?(--[\w-]+)", text, re.MULTILINE)
        self.assertGreater(len(options), 15)
        for short, long in options:
            self.assertTrue(f'"{long}"' in source or short and f'"{short}"' in source, long)

    def test_from_file(self):
        path = self.write("a.toml", rb'''
            tag = "ghcr.io/user/hello:1.0"
            program = "hello.wasm"
            arguments = ["--port", "80"]
            env = ["MODE=auto", "TEXT=a\n\"b\" \u00e4=c"]
            need = ["led:/dev/led=pin,out,optional", 'server:/dev/server=connection,about=Where\, exactly']
            capability = ["filesystem,optional", "ocre:shared_heap"]
            memory = "2M"
            runtime = "wamr/wasip1"
            volume = ["/data/"]
            expose = ["80", "53/udp"]
            label = ["com.example.a=b=c"]
            version = "1.0"
            license = "Apache-2.0"
            source = "https://example.com/hello"
            description = "Says hello"
            compression = "none"
            artifact = false
        ''')
        expected = self.build("-t", "ghcr.io/user/hello:1.0", *self.ALL, self.wasm, "--port", "80").stdout
        self.assertEqual(self.build("--from", path).stdout, expected)

        # The command line wins, and its lists are added
        image = Image(self.build("--from", path, "-t", "other:2", "--version", "2", "-e", "A=B", self.wasm, "x").stdout)
        self.assertEqual(image.top["annotations"]["io.containerd.image.name"], "other:2")
        self.assertEqual(image.manifest["annotations"]["org.opencontainers.image.version"], "2")
        self.assertEqual(image.config["config"]["Env"][-1], "A=B")
        self.assertEqual(image.config["config"]["Cmd"], ["x"])

        path = self.write("b.toml", b'tag = "a:1"\nplatform = ["wasip1/wasm=hello.wasm", "wasip1/arm/v8m=hello.aot"]')
        self.assertEqual(len(Image(self.build("--from", path).stdout).manifest["manifests"]), 2)

        for text, message in ((b"a", "is not valid"), (b"\xff", "is not valid"), (b"tags = 'x'", "no setting 'tags'"),
                              (b"output = 'x'", "no setting 'output'"), (b"tag = 1", "'tag' has to be a string"),
                              (b"env = 'A=B'", "'env' has to be a list of strings"),
                              (b"env = [1]", "'env' has to be a list of strings"),
                              (b"artifact = 1", "'artifact' has to be true or false"),
                              # Without the name of a file, this must not become the directory of this one
                              (b"tag = 'a'\nprogram = 'hello.wasm'\nfile = ['/data=']", "--file is /PATH=FILE"),
                              (b"tag = 'a'\nplatform = ['wasip1/wasm=']", "is not a platform"),
                              (b"program = 1", "'program' has to be a string"),
                              (b"compression = 'zstd'", "none or gzip")):
            with self.subTest(text=text):
                self.fails(message, "build", "--from", self.write("c.toml", text))

    def test_gzip(self):
        image = self.image("--compression", "gzip", self.wasm)
        plain = self.image("--compression", "none", self.wasm)
        self.assertEqual(image.manifest["layers"][0]["mediaType"], "application/vnd.oci.image.layer.v1.tar+gzip")
        self.assertEqual(gzip.decompress(image.layer), plain.layer)
        # The digest of the content, and not the one of the compressed file
        self.assertEqual(image.config, plain.config)

    def test_platforms(self):
        image = self.image("--platform", "wasip1/wasm/lime1", "--platform", "wasip1/arm/v8m=" + self.aot, "--version",
                           "1.0", "--need", "a:/a=null", self.wasm)
        self.assertEqual(image.top["mediaType"], "application/vnd.oci.image.index.v1+json")
        self.assertNotIn("platform", image.top)
        self.assertEqual(image.manifest["annotations"], {"org.opencontainers.image.version": "1.0"})
        wasm, aot = image.manifest["manifests"]
        self.assertEqual(wasm["platform"], {"os": "wasip1", "architecture": "wasm", "variant": "lime1"})
        self.assertEqual(aot["platform"], {"os": "wasip1", "architecture": "arm", "variant": "v8m"})
        for item in (wasm, aot):
            config = image.json(image.json(item)["config"])
            self.assertEqual({key: config[key] for key in item["platform"]}, item["platform"])
            self.assertEqual(config["config"]["Entrypoint"], ["/hello.wasm"])
            self.assertEqual(config["config"]["Labels"].get("org.project-ocre.aot"), "wamr-6" if item is aot else None)
        # The small files, and then the layers
        sizes = [len(image.files[name]) for name in image.names[2:]]
        self.assertEqual(len(sizes), 7)
        self.assertLess(max(sizes[:5]), min(sizes[5:]))

        # Without another file
        self.assertEqual(self.image("--platform", "wasip1/wasm=" + self.wasm).config["os"], "wasip1")
        result = self.build("-t", "a", "--platform", "wasip1/arm=" + self.aot,
                            "--platform", "wasip1/xtensa=" + self.aot)
        self.assertIn(b"Without the platform wasip1/wasm", result.stderr)
        # The same content is only there once
        self.assertEqual(len(Image(result.stdout).names), 2 + 1 + 2 + 2 + 1)

    def test_files(self):
        site = self.directory / "site"
        (site / "b/c").mkdir(parents=True)
        (site / "empty").mkdir()
        (site / "index.html").write_bytes(b"index")
        (site / "b/c/z.txt").write_bytes(b"z" * 513)
        (site / "link").symlink_to(site / "index.html")
        long = f"/{'d' * 100}/{'e' * 54}/{'f' * 100}"
        image = self.image("--file", f"/web={site}", "--file", f"/etc//app.conf={site / 'index.html'}",
                           "--file", f"{long}={self.wasm}", "--file", f"/{'g' * 100}={self.wasm}", self.wasm)
        expected = {"hello.wasm": (0o755, WASM + b"program"), "etc/app.conf": (0o644, b"index"),
                    "web/b/c/z.txt": (0o644, b"z" * 513), "web/index.html": (0o644, b"index"),
                    "web/link": (0o644, b"index"), long[1:]: (0o644, WASM + b"program"),
                    "g" * 100: (0o644, WASM + b"program")}
        with tarfile.open(fileobj=io.BytesIO(image.layer)) as archive:
            files = {member.name: (member.mode, archive.extractfile(member).read()) for member in archive}
            self.assertEqual("hello.wasm", archive.getnames()[0])
        self.assertEqual(expected, files)

        # The order of the options and of the directory does not matter
        self.assertEqual(self.build("-t", "a", "--file", f"/x={self.wasm}", "--file", f"/w={site}", self.wasm).stdout,
                         self.build("-t", "a", "--file", f"/w={site}", "--file", f"/x={self.wasm}", self.wasm).stdout)
        # The root can also get a directory
        self.assertEqual("hello", self.image("--file", f"/={site}", self.wasm).config["config"]["Entrypoint"][0][1:6])

        path = self.write("files.toml", b'tag = "a"\nprogram = "hello.wasm"\nfile = ["/web=site"]\n')
        self.assertEqual(self.build("-t", "a", "--file", f"/web={site}", self.wasm).stdout,
                         self.build("--from", path).stdout)

        (site / "directory").symlink_to(site / "b")
        self.fails("link to a directory", "build", "-t", "a", "--file", f"/web={site}", self.wasm)
        (site / "directory").unlink()
        # The directories count too: there are 3 of them, and 3 files
        for i in range(249):
            (site / f"{i}").write_bytes(b"")
        self.assertNotIn(b"A board", self.build("-t", "a", "--file", f"/web={site}", self.wasm).stderr)
        (site / "more").write_bytes(b"")
        self.assertIn(b"the image has 257 files. A board can usually only use 256",
                      self.build("-t", "a", "--file", f"/web={site}", self.wasm).stderr)

    def test_artifact(self):
        image = self.image("--artifact", "--version", "1.0", self.wasm)
        self.assertEqual(image.manifest["config"]["mediaType"], "application/vnd.wasm.config.v0+json")
        layer, = image.manifest["layers"]
        self.assertEqual(layer["mediaType"], "application/wasm")
        self.assertEqual(layer["annotations"], {"org.opencontainers.image.title": pathlib.Path(self.wasm).name})
        self.assertEqual(image.layer, WASM + b"program")
        self.assertEqual(image.config, {"created": "1970-01-01T00:00:00Z", "os": "wasip1", "architecture": "wasm",
                                        "layerDigests": [layer["digest"]]})
        for more in (["--env", "A=B"], ["--need", "a:/a=null"], ["--label", "a=b"], ["--compression", "gzip"],
                     ["--volume", "/a"], ["--file", "/a=" + self.wasm], ["--expose", "1"], ["--memory", "1"], ["--runtime", "a/b"]):
            with self.subTest(more=more):
                self.fails("has no place for", "build", "-t", "a", "--artifact", *more, self.wasm)
        self.fails("has no place for", "build", "-t", "a", "--artifact", self.wasm, "argument")
        self.fails("compiled file", "build", "-t", "a", "--artifact", "--platform", "wasip1/arm", self.aot)

    def test_output(self):
        path = self.directory / "out.tar"
        result = self.build("-t", "hello", "-o", str(path), self.wasm)
        image = Image(path.read_bytes())
        self.assertEqual(result.stdout.decode().strip(), image.top["digest"])
        self.assertEqual(image.top["annotations"]["io.containerd.image.name"], "hello:latest")
        result = self.build("-t", "hello", "--output", "-", self.wasm)
        self.assertEqual(result.stdout, path.read_bytes())
        self.assertEqual(result.stderr.decode().strip(), image.top["digest"])

        if os.name == "posix":
            import pty
            terminal, end = pty.openpty()
            result = subprocess.run([sys.executable, str(PROGRAM), "build", "-t", "a", self.wasm], stdout=end,
                                    stderr=subprocess.PIPE)
            os.close(end)
            os.close(terminal)
            self.assertIn(b"cannot be written to a terminal", result.stderr)

    def test_output_storage(self):
        images = self.directory / "images"
        options = ["--output-storage", str(images), "--env", "A=B", "--need", "led:/dev/led=pin", "--label", "x=y",
                   self.wasm, "--port", "80"]
        digest = self.build("-t", "hello", *options).stdout.decode().strip()
        image = Image(self.build("-t", "hello", *options[2:]).stdout)
        self.assertEqual(digest, image.top["digest"])
        directory = images / digest.replace(":", "-")
        layer = image.manifest["layers"][0]["digest"].partition(":")[2]
        content = (images / "layers" / layer).read_bytes()
        self.assertEqual(hashlib.sha256(content).hexdigest(), layer)
        self.assertEqual("sha256:" + hashlib.sha256((directory / "manifest").read_bytes()).hexdigest(), digest)
        self.assertEqual(json.loads((directory / "config").read_bytes()), image.config)

        # Ocre has a test that compares all of it with what "ocre load" writes
        info = (directory / "info").read_bytes().split(b"\0")
        program = pathlib.Path(self.wasm).read_bytes()
        self.assertEqual(content[512:512 + len(program)], program)
        for line in (b"program_offset=512", b"program_size=%d" % len(program), b"size=%d" % len(content),
                     b"cmd=80", b"env=A=B", b"need=led=/dev/led=pin", b"label=x=y"):
            self.assertIn(line, info)

        # The next one is added, and the same name replaces the old one
        self.assertEqual((images / "names").read_text(), f"hello:latest={digest}\n")
        other = self.build("-t", "ghcr.io/a/b:1", "--output-storage", str(images), self.wasm).stdout.decode().strip()
        self.build("-t", "hello", "--output-storage", str(images), self.wasm)
        self.assertEqual((images / "names").read_text(), f"ghcr.io/a/b:1={other}\nhello:latest={other}\n")
        self.assertFalse([path for path in images.rglob("*") if path.name.endswith(".new")])

        for more in (["--compression", "gzip"], ["--artifact"], ["--platform", "wasip1/wasm", "--platform",
                                                                 "wasip1/arm=" + self.aot]):
            self.fails("--output-storage is not possible with", "build", "-t", "a", "--output-storage", str(images),
                       *more, self.wasm)
        self.fails("cannot be used together", "build", "-t", "a", "--output-storage", str(images), "-o", "x", self.wasm)

    def test_parallel_storage(self):
        """Two images with the same layer. The second one is stored when the first one is about to rename its file."""
        images = self.directory / "images"
        arguments = ["build", "--output-storage", str(images), "-t"]
        replace = os.replace
        others = []

        def replace_later(source, target):
            if not others:
                others.append(self.run_tool(*arguments, "b", self.wasm))
            replace(source, target)

        with unittest.mock.patch.object(ocre_image.os, "replace", replace_later), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as errors:
            self.assertEqual(ocre_image.main([*arguments, "a", self.wasm]), 0, errors.getvalue())
        self.assertEqual(others[0].returncode, 0, others[0].stderr)
        names = [line.partition("=")[0] for line in (images / "names").read_text().splitlines()]
        self.assertEqual(names, ["b:latest", "a:latest"])

    @unittest.skipUnless(os.name == "posix", "it needs a limit for the size of files")
    def test_failed_storage(self):
        """The image for another platform has the same digest. If its files cannot be written, the old ones stay."""
        images, path = self.directory / "images", str(self.directory / "a.tar")
        self.build("-t", "a", "-o", path, "--platform", "wasip1/wasm", "--platform", f"wasip1/arm={self.aot}",
                   "--env", "A=" + "x" * 5000, self.wasm)
        self.assertEqual(self.run_tool("store", str(images), path).returncode, 0)
        # Its layer is there, so the first file that is too large is one of the settings
        self.assertEqual(self.run_tool("store", "--platform", "wasip1/arm", str(self.directory / "other"), path)
                         .returncode, 0)
        shutil.copytree(self.directory / "other/layers", images / "layers", dirs_exist_ok=True)
        before = {file: file.read_bytes() for file in images.rglob("*") if file.is_file()}
        self.fails("File too large", "store", "--platform", "wasip1/arm", str(images), path,
                   preexec_fn=self.limit_files)
        self.assertEqual({file: file.read_bytes() for file in images.rglob("*") if file.is_file()}, before)
        # A file cannot be replaced, after others were. "index" is also new in this one.
        next(images.glob("sha256-*/index")).unlink()
        before.pop(next(images.glob("sha256-*")) / "index")
        replace = os.replace

        def fail(source, target):
            if target.endswith("/info"):
                raise OSError(5, "Input/output error")
            replace(source, target)

        with unittest.mock.patch.object(ocre_image.os, "replace", fail), \
                contextlib.redirect_stderr(io.StringIO()) as errors:
            self.assertEqual(ocre_image.main(["store", "--platform", "wasip1/arm", str(images), path]), 1)
        self.assertIn("info': Input/output error", errors.getvalue())
        self.assertEqual({file: file.read_bytes() for file in images.rglob("*") if file.is_file()}, before)

        # If the old ones cannot come back either, they are not deleted, and the user hears where they are
        def fail_twice(source, target):
            if source.endswith(".old") and target.endswith("/config"):
                raise OSError(5, "Input/output error")
            fail(source, target)

        with unittest.mock.patch.object(ocre_image.os, "replace", fail_twice), \
                contextlib.redirect_stderr(io.StringIO()) as errors:
            self.assertEqual(ocre_image.main(["store", "--platform", "wasip1/arm", str(images), path]), 1)
        self.assertEqual(errors.getvalue().count("\n"), 1, errors.getvalue())
        name, backup = (images / pathlib.Path(file).relative_to(images.resolve()) for file in re.search(
            r"info': Input/output error\. The old '(\S+/config)' is now '(\S+\.old)'\n$", errors.getvalue()).groups())
        after = {file: file.read_bytes() for file in images.rglob("*") if file.is_file()}
        self.assertNotEqual(after.pop(name), before[name])
        after[name] = after.pop(backup)
        self.assertEqual(after, before)

    @unittest.skipUnless(os.name == "posix", "it needs flock()")
    def test_storage_is_locked(self):
        """The files of an image and its name belong together, so nobody else writes them at the same time"""
        import fcntl
        images = self.directory / "images"
        replace = os.replace
        locked = {}

        def check(source, target):
            directory = os.open(images, os.O_RDONLY)
            try:
                fcntl.flock(directory, fcntl.LOCK_EX | fcntl.LOCK_NB)
                locked[os.path.basename(target)] = False
            except BlockingIOError:
                locked[os.path.basename(target)] = True
            finally:
                os.close(directory)
            replace(source, target)

        with unittest.mock.patch.object(ocre_image.os, "replace", check), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(ocre_image.main(["build", "--output-storage", str(images), "-t", "a", self.wasm]), 0)
        self.assertEqual({name for name, state in locked.items() if state}, {"manifest", "config", "info", "names"})

    def foreign(self, *layers, pack=None, index=None, config=None, **more):
        """The file of an image as another program could write it. The layers are lists of names, or of
        tarfile.TarInfo, with contents, or the bytes of the file. The index has the fields for its entry."""
        layout = ocre_image.Layout()
        descriptors, digests = [], []
        for layer in layers or [[("hello.wasm", WASM)]]:
            data = io.BytesIO(layer if isinstance(layer, bytes) else b"")
            with tarfile.open(fileobj=data, mode="w") if not data.getvalue() else contextlib.nullcontext() as archive:
                for name, content in layer if archive else []:
                    member = name if isinstance(name, tarfile.TarInfo) else tarfile.TarInfo(name)
                    member.size = len(content)
                    archive.addfile(member, io.BytesIO(content))
            data = data.getvalue()
            digests.append(ocre_image.digest_of(data))
            descriptors.append(layout.add(ocre_image.LAYER + ("+gzip" if pack else ""), pack(data) if pack else data))
        config = layout.add(ocre_image.CONFIG, ocre_image.to_json({
            "os": "wasip1", "architecture": "wasm", "config": config or {"Entrypoint": ["/hello.wasm"]},
            "rootfs": {"type": "layers", "diff_ids": digests}, **more}))
        image = layout.add(ocre_image.MANIFEST, ocre_image.to_json({
            "schemaVersion": 2, "mediaType": ocre_image.MANIFEST, "config": config, "layers": descriptors}))
        if index is not None:
            image = layout.add(ocre_image.INDEX, ocre_image.to_json({
                "schemaVersion": 2, "mediaType": ocre_image.INDEX, "manifests": [{**image, **index}]}))
        layout.images = [{**image, "annotations": {ocre_image.NAME_ANNOTATION: "a:1"}}]
        count = len(list(self.directory.glob("foreign-*")))
        return self.write(f"foreign-{count}.tar", layout.to_bytes())

    def stored(self, path):
        """Returns its settings"""
        images = self.directory / "images"
        shutil.rmtree(images, ignore_errors=True)
        result = self.run_tool("store", str(images), path)
        self.assertEqual(result.returncode, 0, result.stderr)
        info, = images.glob("sha256-*/info")
        return dict(line.split("=", 1) for line in info.read_text().split("\0") if line)

    @staticmethod
    def link(name, target, kind=tarfile.SYMTYPE):
        member = tarfile.TarInfo(name)
        member.type, member.linkname = kind, target
        return member, b""

    def test_store_like_ocre(self):
        """What "ocre load" accepts from other programs"""
        for system, architecture in (("wasi", "wasm"), ("wasi", "wasm32"), ("wasip1", "wasm")):
            fields = {"os": system, "architecture": architecture}
            for index in (None, {}, {"platform": fields}):
                with self.subTest(fields=fields, index=index):
                    self.assertEqual(self.stored(self.foreign(index=index, **fields))["platform"], "wasip1/wasm")
        program = ("lib/real.wasm", WASM)
        for links in ([self.link("hello.wasm", "lib/real.wasm")], [self.link("hello.wasm", "/lib/../../lib/real.wasm")],
                      [self.link("a", "lib"), self.link("hello.wasm", "a/real.wasm")],
                      [self.link("a/b", "/lib/real.wasm"), self.link("hello.wasm", "a/b")],
                      [self.link("hello.wasm", "lib/real.wasm", tarfile.LNKTYPE)]):
            info = self.stored(self.foreign([program, *links]))
            self.assertEqual((info["program"], info["program_offset"]), ("hello.wasm", "512"))
        # The long names of each format
        for form in (tarfile.USTAR_FORMAT, tarfile.GNU_FORMAT, tarfile.PAX_FORMAT):
            for name in ("d" * 90 + "/" + "p" * 90, *(["d" * 200 + "/" + "p" * 200, "\u00e9" * 80]
                                                      if form != tarfile.USTAR_FORMAT else [])):
                data = io.BytesIO()
                with tarfile.open(fileobj=data, mode="w", format=form) as archive:
                    # A long target of a link is not possible in the first one
                    links = [("k", "d" * 90), ("hello.wasm", "k/" + "p" * 90)] if form == tarfile.USTAR_FORMAT else [
                        ("hello.wasm", "/" + name)]
                    for member, content in ((tarfile.TarInfo(name), WASM), *(self.link(*link) for link in links)):
                        member.size = len(content)
                        archive.addfile(member, io.BytesIO(content))
                offset = int(self.stored(self.foreign(data.getvalue()))["program_offset"])
                self.assertEqual(data.getvalue()[offset:offset + 8], WASM)
        # Several parts, one after the other
        self.stored(self.foreign(pack=lambda data: gzip.compress(data[:700]) + gzip.compress(data[700:])))
        # The program of another runtime engine
        self.stored(self.foreign([("hello.wasm", b"text")], os="other", architecture="script"))
        self.assertNotIn("created", self.stored(self.foreign(created="yesterday")))
        self.assertIn("created", self.stored(self.foreign(created="2026-12-30T09:15:00.123Z")))

    def changed(self, old, new):
        """An image with something else in its index.json"""
        with tarfile.open(self.foreign()) as archive:
            files = [(member.name, archive.extractfile(member).read(), 0o644) for member in archive]
        self.assertIn(old, files[0][1])
        return self.write("changed.tar", ocre_image.tar([("index.json", files[0][1].replace(old, new, 1), 0o644),
                                                        *files[1:]]))

    def test_damaged_tar(self):
        """Ocre refuses the same. The module tarfile ignores everything after the damage, without a word."""
        def entry(kind, data, name=b"a", **fields):
            header = bytearray(ocre_image.tar_entry("a", data, 0o644))
            for start, value in {0: name.ljust(100, b"\0"), 156: kind, **fields.pop("more", {})}.items():
                header[start:start + len(value)] = value
            header[148:156] = b" " * 8
            header[148:156] = b"%06o\0 " % sum(header[:512])
            return bytes(header)

        program, end = ocre_image.tar_entry("hello.wasm", WASM, 0o755), bytes(1024)
        for message, data in (
                ("an empty block between", program + bytes(512) + program + end),
                ("is not complete", program), ("is not complete", program + bytes(512)),
                ("is not complete", program[:700]), ("is not complete", program + end[:-1]),
                ("is damaged", program + b"x" + program[1:] + end),
                ("a number is not valid", program + entry(b"0", b"", more={124: b"9"}) + end),
                ("a sparse file", program + entry(b"S", b"") + end),
                ("a sparse file", program + entry(b"x", b"22 GNU.sparse.major=1\n") + program + end),
                ("an extension that is damaged", program + entry(b"x", b"99 path=a\n") + program + end),
                ("an extension that is damaged", program + entry(b"x", b"hello") + program + end),
                ("an extension that is not valid", program + entry(b"g", b"10 path=a\n") + program + end),
                ("an extension that is not valid", program + entry(b"x", b"10 size=x\n") + program + end),
                # Python does not read a number with so many digits
                ("an extension that is not valid", program + entry(b"x", b"5011 size=%s\n" % (b"9" * 5000)) + program + end),
                ("an extension that is too large", program + entry(b"L", bytes(16385)) + program + end),
                ("a path that is too long", program + entry(b"L", b"x" * 1025) + program + end),
                ("a file without a name", program + entry(b"0", b"", name=b"") + end),
                ("removes a file without a name", program + entry(b"0", b"", name=b".wh.") + end)):
            with self.subTest(message=message):
                self.fails(message, "store", str(self.directory / "images"), self.foreign(data))
        # The same in the file of the image itself
        data = entry(b"x", b"5011 size=%s\n" % (b"9" * 5000)) + program + end
        self.fails("is not a tar file with an image", "push", self.write("numbers.tar", data))
        # What is after the end does not matter. The oldest format has no type, and GNU tar can write a size as bytes.
        self.stored(self.foreign(program + end + b"x" * 512))
        self.stored(self.foreign(program + entry(b"\0", b"", name=b"d/") + entry(b"\0", b"", name=b"d/e") + end))
        self.stored(self.foreign(program + entry(b"0", b"1", more={124: b"\x80" + bytes(10) + b"\1"}) + end))

    def test_store_refuses(self):
        """The same as "ocre load", because later it would only fail on the board"""
        need = {"Entrypoint": ["/hello.wasm"], "Labels": {"org.project-ocre.need.a": "nonsense"}}
        platform = {"platform": {"os": "wasip1", "architecture": "arm"}}
        for message, path in (
                ("The need 'a' is not valid", self.foreign(config=need)),
                ("is a component", self.foreign([("hello.wasm", b"\0asm\x0d\0\1\0")])),
                ("is a program for Linux", self.foreign([("hello.wasm", b"\x7fELF\2\1\1\0")])),
                ("no label 'org.project-ocre.aot'", self.foreign([("hello.wasm", AOT)], architecture="arm")),
                ("has no program for the platform", self.foreign(index=platform)),
                ("is empty", self.foreign([("hello.wasm", b"")], os="other")),
                ("does not say its platform", self.foreign(os="")),
                ("does not say which program", self.foreign(config={"Env": ["A=B"]})),
                ("is not NAME=VALUE", self.foreign(config={"Cmd": ["/hello.wasm"], "Env": ["A"]})),
                ("257 entries", self.foreign(config={"Cmd": ["/hello.wasm"] * 257})),
                ("absolute path of a directory", self.foreign(config={"Cmd": ["/hello.wasm"], "Volumes": {"a": {}}})),
                ("has a NUL character", self.foreign(config={"Cmd": ["/hello.wasm"], "Env": ["A=B\0size=0"]})),
                ("has a NUL character", self.foreign(config={"Cmd": ["/hello.wasm"], "Labels": {"a\0b": "c"}})),
                ("has no file", self.foreign([self.link("hello.wasm", "hello.wasm")])),
                ("is a link to nothing", self.foreign([self.link("hello.wasm", "x", tarfile.LNKTYPE)])),
                ("is a device", self.foreign([("hello.wasm", WASM), self.link("x", "", tarfile.FIFOTYPE)])),
                ("has '..' in it", self.foreign([("hello.wasm", WASM), ("../x", b"")])),
                ("is not a directory", self.foreign([("hello.wasm", WASM), self.link("a", "b"), ("a/x", b"")])),
                ("has 33 layers", self.foreign(*[[("hello.wasm", WASM)]] * 33)),
                ("another platform than the image", self.foreign(index={
                    "platform": {"os": "wasip1", "architecture": "wasm"}}, architecture="arm")),
                # A compressed layer that does not say so
                ("is not complete", self.foreign(gzip.compress(ocre_image.tar([("hello.wasm", WASM, 0o644)])))),
                ("is not a valid image", self.foreign(pack=lambda data: data)),
                ("is not a valid image", self.foreign(pack=lambda data: gzip.compress(data)[:-9]))):
            with self.subTest(message=message):
                self.fails(message, "store", str(self.directory / "images"), path)
        # A value with another type, or that is there twice
        for config in ({"Cmd": ["/hello.wasm", 1]}, {"Cmd": "/hello.wasm"}, {"Labels": {"a": 1}}, {"Labels": ["a"]},
                       {"Volumes": ["/v"]}, {"ExposedPorts": ["80/tcp"]}, {"WorkingDir": 1}, {"User": 0},
                       {"Env": {"A=B": 1}}):
            with self.subTest(config=config):
                self.fails("is not a valid image", "store", str(self.directory / "images"),
                           self.foreign(config={"Entrypoint": ["/hello.wasm"], **config}))
        for old, new in ((b'"schemaVersion":2', b'"schemaVersion":1'), (b',"schemaVersion":2', b""),
                         (b'"mediaType":"application/vnd.oci.image.index.v1+json"', b'"mediaType":"x"'),
                         (b'"size":', b'"size":"1","x":'), (b'"digest":"sha256:', b'"digest":"sha512:'),
                         (b'"annotations":{', b'"annotations":1,"x":{'), (b'"size":', b'"artifactType":1,"size":'),
                         (b'"size":', b'"size":NaN,"x":'), (b'{', b'{"manifests":[],'), (b'{', "\ufeff{".encode())):
            with self.subTest(new=new):
                self.fails("is not a valid image", "store", str(self.directory / "images"), self.changed(old, new))
        for old, new in ((b'"size":', b'"artifactType":"a/b","size":'), (b'[', b'[],"x":[')):
            self.fails("has no image", "store", str(self.directory / "images"), self.changed(old, new))
        self.fails("has an image without a name", "store", str(self.directory / "images"),
                   self.changed(b'"a:1"', b'"sha256:1"'))
        # The limit of the documents, which "build" has too
        with unittest.mock.patch.object(ocre_image, "MAX_DOCUMENT", 1 << 20):
            large = self.foreign(config={"Cmd": ["/hello.wasm"], "Env": ["A=" + "x" * 65536]})
        self.fails("The limit of Ocre is 65536", "store", str(self.directory / "images"), large)
        self.assertFalse((self.directory / "images").exists())
        # A small file can become very large
        with unittest.mock.patch.object(ocre_image, "MAX_LAYER", 1000):
            self.assertEqual(len(ocre_image.read_layer(gzip.compress(bytes(1000)), ocre_image.LAYER + "+gzip")), 1000)
            with self.assertRaisesRegex(ocre_image.ImageError, "larger than 1 GB"):
                ocre_image.read_layer(gzip.compress(bytes(1001)), ocre_image.LAYER + "+gzip")

    def test_store(self):
        tar, images = str(self.directory / "a.tar"), self.directory / "images"
        platforms = ["--platform", "wasip1/wasm", "--platform", "wasip1/arm=" + self.aot]
        self.build("-t", "hello", "-o", tar, "--compression", "gzip", *platforms, self.wasm)
        for platform, program in (("wasip1/wasm", self.wasm), ("wasip1/arm", self.aot)):
            result = self.run_tool("store", "--platform", platform, str(images), tar)
            self.assertEqual(result.stdout, b"Stored hello:latest\n", result.stderr)
            directory, = images.glob("sha256-*")
            info = dict(line.split("=", 1) for line in (directory / "info").read_text().split("\0") if line)
            self.assertEqual(info["platform"], platform)
            offset, size = int(info["program_offset"]), int(info["program_size"])
            content = (images / "layers" / info["program_layer"]).read_bytes()
            self.assertEqual(content[offset:offset + size], pathlib.Path(program).read_bytes())
            self.assertTrue((directory / "index").exists())
        # A link stays, and only its target changes
        (images / "names").rename(self.directory / "real names")
        (images / "names").symlink_to(self.directory / "real names")
        self.assertEqual(self.run_tool("store", str(images), tar).returncode, 0)
        self.assertTrue((images / "names").is_symlink())
        self.assertIn("hello:latest=", (self.directory / "real names").read_text())
        self.fails("no program for the platform wasip1/x", "store", "--platform", "wasip1/x", str(images), tar)
        self.build("-t", "hello", "-o", tar, "--artifact", self.wasm)
        self.fails("Artifact", "store", str(images), tar)
        self.fails("not a tar file", "store", str(images), self.wasm)

    def others(self, *layers):
        """How many other files an image with these layers has. They are lists of names."""
        packed = []
        for names in layers:
            data = io.BytesIO()
            with tarfile.open(fileobj=data, mode="w") as archive:
                for name in names:
                    member = tarfile.TarInfo(name.rstrip("/"))
                    member.type = tarfile.DIRTYPE if name.endswith("/") else tarfile.REGTYPE
                    member.size = 0 if name.endswith("/") else len(WASM)
                    archive.addfile(member, io.BytesIO(WASM))
            packed.append(data.getvalue())
        info = ocre_image.describe({"os": "wasip1", "architecture": "wasm", "config": {"Cmd": ["a/b.wasm"]}}, packed)
        return int(re.search(rb"others=(\d+)", info)[1])

    def test_others(self):
        for expected, *layers in (
                (0, ["a/b.wasm"]),
                (0, ["a/", "a/b.wasm"]),
                (2, ["a/b.wasm", "web/x"]),
                (4, ["a/b.wasm", "a/c", "web/", "web/x", "web/y"]),
                (1, ["a/b.wasm", "web/x"], ["web/.wh.x", "web/"]),
                # The directory stays
                (1, ["a/b.wasm", "web/x"], ["web/.wh.x"]),
                (0, ["a/b.wasm", "web/x"], [".wh.web"]),
                (2, ["a/b.wasm", "web/x", "web/y/z"], ["web/.wh..wh..opq", "web/n"]),
                (1, ["a/b.wasm", "web/x"], ["web"])):
            self.assertEqual(expected, self.others(*layers), layers)

    def layered(self, *layers, config=None):
        """An image with these layers, which are lists of names and contents. Returns what is wrong with it."""
        packed = [ocre_image.tar((name, WASM + data, 0o644) for name, data in layer) for layer in layers]
        try:
            info = ocre_image.describe({"os": "wasip1", "architecture": "wasm",
                                        "config": config or {"Entrypoint": ["/a/b.wasm"]}}, packed)
        except ocre_image.ImageError as error:
            return str(error)
        fields = dict(line.split("=", 1) for line in info.decode().split("\0") if line)
        offset, size = int(fields["program_offset"]), int(fields["program_size"])
        content, = {data for data in packed if hashlib.sha256(data).hexdigest() == fields["program_layer"]}
        return content[offset + len(WASM):offset + size]

    def test_layers(self):
        low, high = [("a/b.wasm", b"low")], [("./a/b.wasm", b"high")]
        self.assertEqual(self.layered(low), b"low")
        self.assertEqual(self.layered(low, high), b"high")
        self.assertEqual(self.layered(low, [("other", b"")]), b"low")
        self.assertEqual(self.layered(low, [("a/.wh.b.wasm", b"")], high), b"high")
        self.assertEqual(self.layered(low, config={"WorkingDir": "/a", "Cmd": ["b.wasm"]}), b"low")
        for deleted in ("a/.wh.b.wasm", ".wh.a", "a/.wh..wh..opq", ".wh..wh..opq", "a"):
            self.assertIn("no file '/a/b.wasm'", self.layered(low, [(deleted, b"")]), deleted)
        self.assertIn("no file", self.layered([("b", b"")]))

    def test_time(self):
        self.environment["SOURCE_DATE_EPOCH"] = "1798475337"
        self.assertEqual(self.image(self.wasm).config["created"], "2026-12-28T16:28:57Z")
        for value in ("x", "9" * 30):
            self.environment["SOURCE_DATE_EPOCH"] = value
            self.fails("SOURCE_DATE_EPOCH", "build", "-t", "a", self.wasm)

    def test_notes(self):
        result = self.build("-t", "a", "--need", "a:/a=timer", "--need", "b:/b=pin", "--need", "c:/c=null",
                            "--need", "d:/d=random", self.wasm)
        self.assertIn(b"experimental, and can change in a later Ocre: pin, random, timer\n", result.stderr)
        self.assertNotIn(b"Note", self.build("-t", "a", "--need", "a:/a=null", self.wasm).stderr)

    def test_separator(self):
        """As in other programs, "--" can be before the file"""
        self.assertEqual(self.image("--", self.wasm, "--", "a").config["config"]["Cmd"], ["--", "a"])
        self.fails("file is missing", "build", "-t", "a", "--")

    def test_empty_values(self):
        """A script can have a variable that is not set"""
        for option, message in (("--sign-key", "--sign-key is empty"), ("-o", "--output is empty"),
                                ("--output-storage", "--output-storage is empty"), ("--depfile", "--depfile is empty"),
                                ("--memory", "'' is not a size"), ("--runtime", "--runtime is ENGINE/INTERFACE"),
                                ("--from", "")):
            with self.subTest(option=option):
                self.fails(message, "build", "-t", "a", option, "", self.wasm)
        path = self.write("a.toml", b'tag = "a"\nmemory = "2M"')
        self.fails("is not a size", "build", "--from", path, "--memory", "", self.wasm)
        for value in (b'""', b'["a", ""]'):
            path = self.write("b.toml", b"sign-key = " + value)
            self.fails("--sign-key is empty", "build", "--from", path, "-t", "a", self.wasm)
        self.fails("--sign-key is empty", "sign", "--sign-key", "", self.wasm)

    def test_older_platform_names(self):
        """They become the ones that Ocre uses"""
        for name in ("wasi/wasm", "wasi/wasm32", "wasip1/wasm32"):
            self.assertEqual(self.image("--platform", name, self.wasm).config, self.image(self.wasm).config)
        self.fails("platform is there twice", "build", "-t", "a", "--platform", "wasi/wasm", "--platform", "wasip1/wasm",
                   self.wasm)

    def limit_files(self):
        """In the new process: a file cannot be larger than this, as if the disk was full"""
        import resource
        resource.setrlimit(resource.RLIMIT_FSIZE, (4096, 4096))

    @unittest.skipUnless(os.name == "posix", "it needs a limit for the size of files")
    def test_failed_output(self):
        """The old file stays, and nothing else is left"""
        output, images = self.write("a.tar", b"old"), self.directory / "images"
        large = self.write("large.wasm", WASM + bytes(10000))
        before = sorted(os.listdir(self.directory))
        self.fails("a.tar': File too large", "build", "-t", "a", "-o", output, large, preexec_fn=self.limit_files)
        self.assertEqual(pathlib.Path(output).read_bytes(), b"old")
        self.assertEqual(before, sorted(os.listdir(self.directory)))
        self.fails("File too large", "build", "-t", "a", "--output-storage", str(images), large,
                   preexec_fn=self.limit_files)
        self.assertEqual([], [path for path in images.rglob("*") if path.is_file()])

    @unittest.skipUnless(os.name == "posix", "it needs /dev/stdout and named pipes")
    def test_other_outputs(self):
        expected = self.build("-t", "a", self.wasm).stdout
        digest = b"sha256:" + hashlib.sha256(Image(expected).blob(Image(expected).top)).hexdigest().encode() + b"\n"
        self.assertEqual(self.build("-t", "a", "-o", "/dev/stdout", self.wasm).stdout, expected + digest)
        # Also if it leads to a file, which nothing may replace
        with open(self.directory / "out", "w+b") as file:
            command = [sys.executable, str(PROGRAM), "build", "-t", "a", "-o", "/dev/stdout", self.wasm]
            subprocess.run(command, stdout=file, stderr=subprocess.DEVNULL, check=True)
            self.assertEqual(os.fstat(file.fileno()).st_ino, (self.directory / "out").stat().st_ino)

        os.mkfifo(self.directory / "pipe")
        with open(self.directory / "copy", "wb") as file:
            reader = subprocess.Popen(["cat", str(self.directory / "pipe")], stdout=file)
        self.addCleanup(reader.wait)
        self.addCleanup(reader.kill)
        self.build("-t", "a", "-o", str(self.directory / "pipe"), self.wasm)
        self.assertTrue((self.directory / "pipe").is_fifo())
        reader.wait(60)
        self.assertEqual((self.directory / "copy").read_bytes(), expected)

        # A link stays a link, and the permissions stay too
        target = pathlib.Path(self.write("target", b"old"))
        target.chmod(0o600)
        (self.directory / "link").symlink_to(target)
        self.build("-t", "a", "-o", str(self.directory / "link"), self.wasm)
        self.assertTrue((self.directory / "link").is_symlink())
        self.assertEqual((target.read_bytes(), target.stat().st_mode & 0o777), (expected, 0o600))

    def test_output_is_input(self):
        before = pathlib.Path(self.wasm).read_bytes()
        self.fails("cannot be the output", "build", "-t", "a", "-o", self.wasm, self.wasm)
        self.assertEqual(pathlib.Path(self.wasm).read_bytes(), before)
        # Otherwise, each image would have the one before in it
        path = str(self.directory / "a.tar")
        self.build("-t", "a", "-o", path, "--file", f"/x={self.directory}", self.wasm)
        self.fails("cannot be the output", "build", "-t", "a", "-o", path, "--file", f"/x={self.directory}", self.wasm)

    @unittest.skipUnless(hasattr(os, "mkfifo"), "it needs named pipes")
    def test_pipe_as_input(self):
        """This would wait until somebody writes into it"""
        path = str(self.directory / "pipe")
        os.mkfifo(path)
        self.fails("pipe' is not a file", "build", "-t", "a", "--file", "/a=" + path, self.wasm, timeout=60)
        self.fails("pipe' is not a file", "build", "-t", "a", path, timeout=60)

    def test_limits(self):
        """An image that is over one of them would only fail when Ocre loads it"""
        for option, value in (("--label", "l{}=x"), ("--env", "E{}=x"), ("--expose", "{}"), ("--volume", "/v{}")):
            options = [f"{option}={value.format(i)}" for i in range(1, 258)]
            with self.subTest(option=option):
                self.build("-t", "a", *options[:256], self.wasm)
                self.fails("257 entries. The limit of Ocre is 256", "build", "-t", "a", *options, self.wasm)
        self.build("-t", "a", self.wasm, *["x"] * 256)
        self.fails("'Cmd' has 257 entries", "build", "-t", "a", self.wasm, *["x"] * 257)

        # Ocre also counts the directories
        site = self.directory / "site"
        for i in range(2047):
            (site / str(i)).mkdir(parents=True)
            (site / str(i) / "x").write_bytes(b"")
        self.assertIn(b"has 4096 files", self.build("-t", "a", "--file", f"/w={site}", self.wasm).stderr)
        (site / "x").write_bytes(b"")
        self.fails("there are more than 4096 files", "build", "-t", "a", "--file", f"/w={site}", self.wasm)
        # It does not look at the rest of the files
        with self.assertRaisesRegex(ocre_image.ImageError, "more than 4096 files"):
            ocre_image.list_files([ocre_image.tar([(str(i), b"", 0o644) for i in range(4097)])[:-1024] + b"wrong" * 1000])

        # The program and the files together. The real limit would need a lot of memory.
        size = len(ocre_image.tar([("hello.wasm", WASM + b"program", 0o755), ("a", bytes(3000), 0o644)]))
        arguments = ["build", "-t", "a", "-o", str(self.directory / "out"), "--file",
                     "/a=" + self.write("a", bytes(3000)), self.wasm]
        for limit, status in ((size, 0), (size - 1, 1)):
            with unittest.mock.patch.object(ocre_image, "MAX_LAYER", limit), contextlib.redirect_stdout(io.StringIO()), \
                    contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(ocre_image.main(arguments), status)

    def test_depfile(self):
        site = self.directory / "a site"
        (site / "b").mkdir(parents=True)
        (site / "b" / "$#").write_bytes(b"x")
        output, depfile = str(self.directory / "a.tar"), self.directory / "a.d"
        self.build("-t", "a", "-o", output, "--depfile", str(depfile), "--file", f"/x={site}", self.wasm)
        escaped = str(site).replace(" ", "\\ ")
        self.assertEqual(depfile.read_text(), f"{output}: {escaped} {escaped}/b {escaped}/b/$$\\# {self.wasm}\n")
        self.fails("--depfile needs -o", "build", "-t", "a", "--depfile", str(depfile), self.wasm)
        # No file is lost, also not with another name
        before = pathlib.Path(output).read_bytes()
        (self.directory / "link").symlink_to(output)
        os.link(self.wasm, self.directory / "hard")
        for message, path in (("No such file", "none/a.d"), ("cannot be the output", "hello.wasm"),
                              ("cannot be the output", "hard"), ("are the same file", "a.tar"),
                              ("are the same file", "link")):
            with self.subTest(path=path):
                self.fails(message, "build", "-t", "b", "-o", output, "--depfile", str(self.directory / path), self.wasm)
                self.assertEqual(pathlib.Path(output).read_bytes(), before)
        self.assertEqual(pathlib.Path(self.wasm).read_bytes(), WASM + b"program")
        self.fails("are the same file", "build", "-t", "b", "-o", str(self.directory / "new"), "--depfile",
                   str(self.directory / "new"), self.wasm)
        if shutil.which("openssl"):
            path = self.write("a.toml", b'tag = "a"\nprogram = "hello.wasm"\nsign-key = "key.key"')
            key = make_key(self.directory)
            other = make_key(self.directory, "other", P521)
            self.build("--from", path, "-o", output, "--depfile", str(depfile), "--sign-key", other)
            self.assertEqual(depfile.read_text(), f"{output}: {path} {self.wasm} {key} {other}\n")

    def test_arguments(self):
        """Everything after the file is for the program, whatever it is"""
        for arguments in (["--help"], ["--e"], ["-t", "x"], ["a", "--", "b"], ["-"]):
            with self.subTest(arguments=arguments):
                self.assertEqual(self.image(self.wasm, *arguments).config["config"]["Cmd"], arguments)

    def test_errors(self):
        def write(name, data):
            return self.write(name, data)

        long = "a" * 97 + ".wasm"
        cases = (
            ("needs a name", self.wasm),
            ("is not a name for an image", "-t", "Hello", self.wasm),
            ("Its name is 'docker.io/library/hello'", "-t", "docker.io/hello", self.wasm),
            ("cannot be in the name", "-t", "a@sha256:" + "0" * 64, self.wasm),
            ("file is missing", "-t", "a"),
            ("No such file", "-t", "a", str(self.directory / "none.wasm")),
            ("irectory", "-t", "a", str(self.directory)),
            ("No such file", "-t", "a", "-o", str(self.directory / "none" / "a.tar"), self.wasm),
            ("is a component (wasip2)", "-t", "a", write("c.wasm", b"\0asm\x0d\0\1\0")),
            ("version of WebAssembly", "-t", "a", write("v.wasm", b"\0asm\2\0\0\0")),
            ("is a program for Linux", "-t", "a", write("elf", b"\x7fELF\2\1\1\0")),
            ("is not a WebAssembly file", "-t", "a", write("empty", b"")),
            ("is not a WebAssembly file", "-t", "a", write("short", b"\0aot")),
            ("is too long", "-t", "a", write(long, WASM)),
            ("cannot begin with '.wh.'", "-t", "a", write(".wh.a", WASM)),
            ("needs the processor", "-t", "a", self.aot),
            ("its platform is wasip1/wasm", "-t", "a", "--platform", "wasip1/arm", self.wasm),
            ("is not a platform", "-t", "a", "--platform", "wasip1", self.wasm),
            ("is not a platform", "-t", "a", "--platform", "a/b/c/d", self.wasm),
            ("is not a platform", "-t", "a", "--platform", "wasip1/wasm=", self.wasm),
            ("does not run components", "-t", "a", "--platform", "wasip2/wasm", self.wasm),
            ("platform is there twice", "-t", "a", "--platform", "a/b", "--platform", "a/b", self.wasm),
            ("Nothing uses", "-t", "a", "--platform", "wasip1/wasm=" + self.wasm, self.wasm),
            ("--need is NAME:NEED", "-t", "a", "--need", "/dev/led=pin", self.wasm),
            ("is not a name for a need", "-t", "a", "--need", "A:/a=null", self.wasm),
            ("'/a=gpio,out'. The protocols are", "-t", "a", "--need", "a:/a=gpio,out", self.wasm),
            ("'pin' has in, out, edge", "-t", "a", "--need", "a:/a=pin,output", self.wasm),
            ("'null' has no words", "-t", "a", "--need", "a:/a=null,ro", self.wasm),
            ("cannot have both 'ro' and 'wo'", "-t", "a", "--need", "a:/a=topic,ro,wo", self.wasm),
            ("two needs with the name 'a'", "-t", "a", "--need", "a:/a=null", "--need", "a:/b=null", self.wasm),
            ("is longer than 256 bytes", "-t", "a", "--need", "a:/a=null,about=" + "a" * 250, self.wasm),
            ("There are 33 needs", "-t", "a", *[f"--need=n{i}:/{i}=null" for i in range(33)], self.wasm),
            ("is not a size", "-t", "a", "--memory", "2MB", self.wasm),
            ("is not the name of a capability", "-t", "a", "--capability", "A", self.wasm),
            ("--runtime is ENGINE/INTERFACE", "-t", "a", "--runtime", "wamr", self.wasm),
            ("--env is NAME=VALUE", "-t", "a", "--env", "HOME", self.wasm),
            ("--env is NAME=VALUE", "-t", "a", "--env", "=x", self.wasm),
            ("'A' is there twice", "-t", "a", "--env", "A=1", "--env", "A=2", self.wasm),
            ("control character", "-t", "a", "--env", "A\n=1", self.wasm),
            ("control character", "-t", "a", "--env", "A\x9b=1", self.wasm),
            ("not valid UTF-8", "-t", "a", "--env", b"A=\xff", self.wasm),
            ("not valid UTF-8", "-t", "a", self.wasm, b"\xff"),
            ("absolute path", "-t", "a", "--volume", "data", self.wasm),
            ("absolute path", "-t", "a", "--volume", "/", self.wasm),
            ("has '..' in it", "-t", "a", "--volume", "/a/..", self.wasm),
            ("'/a' is there twice", "-t", "a", "--volume", "/a", "--volume", "/a/", self.wasm),
            ("--file is /PATH=FILE", "-t", "a", "--file", "/a", self.wasm),
            ("--file is /PATH=FILE", "-t", "a", "--file", "/a=", self.wasm),
            ("--file is /PATH=FILE", "-t", "a", "--file", "a=" + self.wasm, self.wasm),
            ("has '..' in it", "-t", "a", "--file", "/a/../b=" + self.wasm, self.wasm),
            ("cannot be in it", "-t", "a", "--file", "/a=" + self.wasm, "--file", "/a/b=" + self.wasm, self.wasm),
            ("'/hello.wasm' is not a directory, so", "-t", "a", "--file", "/hello.wasm/b=" + self.wasm, self.wasm),
            ("'/hello.wasm' is the program", "-t", "a", "--file", "/hello.wasm=" + self.wasm, self.wasm),
            ("'a' is there twice", "-t", "a", "--file", "/a=" + self.wasm, "--file", "//a=" + self.wasm, self.wasm),
            ("begin with '.wh.'", "-t", "a", "--file", "/a/.wh.b/c=" + self.wasm, self.wasm),
            ("not only '/'", "-t", "a", "--file", "/=" + self.wasm, self.wasm),
            ("is too long", "-t", "a", "--file", f"/{'a' * 101}=" + self.wasm, self.wasm),
            ("is too long", "-t", "a", "--file", f"/{'a' * 156}/b=" + self.wasm, self.wasm),
            ("No such file", "-t", "a", "--file", "/a=/missing", self.wasm),
            ("--expose is PORT", "-t", "a", "--expose", "http", self.wasm),
            ("--expose is PORT", "-t", "a", "--expose", "65536", self.wasm),
            ("--expose is PORT", "-t", "a", "--expose", "80/sctp", self.wasm),
            ("'80/tcp' is there twice", "-t", "a", "--expose", "80", "--expose", "80/tcp", self.wasm),
            ("--label is NAME=VALUE", "-t", "a", "--label", "a", self.wasm),
            ("belongs to Ocre", "-t", "a", "--label", "org.project-ocre.need.a=/a=null", self.wasm),
            ("The limit of Ocre is 65536", "-t", "a", "--label", "a=" + "a" * 65536, self.wasm),
            ("limit of Ocre is 64 platforms", "-t", "a", *[f"--platform=wasip1/a{i}" for i in range(65)], self.aot),
        )
        for message, *arguments in cases:
            with self.subTest(arguments=arguments):
                self.fails(message, "build", *arguments)

        # Too large to do it with a real file
        with open(self.directory / "large.wasm", "wb") as file:
            file.write(WASM)
            file.truncate(1024 ** 3 + 1)
        self.fails("larger than 1 GB", "build", "-t", "a", str(self.directory / "large.wasm"))

        # An abbreviation today could be another option tomorrow
        self.assertEqual(self.run_tool("build", "-t", "a", "--vers", "1", self.wasm).returncode, 2)
        self.assertEqual(self.run_tool().returncode, 2)


class Registry(http.server.ThreadingHTTPServer):
    """A registry in memory, which can also do what the real ones do: ask for a login, keep the files on another
    server, or fail"""

    def __init__(self, login=None, storage=None, fail=None, referrers=False, challenge=None):
        super().__init__(("127.0.0.1", 0), RegistryHandler)
        self.login = login
        # It finds the signatures of an image by itself
        self.referrers = referrers
        self.storage = storage
        self.fail = fail or {}
        # How it asks for a login. Each line is one header.
        self.challenge = challenge
        self.blobs = {}
        self.manifests = {}
        self.requests = []
        self.host = f"127.0.0.1:{self.server_port}"
        self.thread = threading.Thread(target=self.serve_forever)
        self.thread.start()

    def close(self):
        self.shutdown()
        self.thread.join()
        self.server_close()

    def handle_error(self, request, client_address):
        # The client closes the connection when it gives up
        pass


class RegistryHandler(http.server.BaseHTTPRequestHandler):
    TOKEN = "Bearer secret-token"

    def log_message(self, *arguments):
        pass

    def answer(self, status, content=b"", **headers):
        if isinstance(status, bytes):
            # Exactly this
            self.close_connection = True
            return self.wfile.write(status)
        self.send_response(status)
        for name, values in headers.items():
            for value in values if isinstance(values, list) else [values]:
                self.send_header(name.replace("_", "-"), value)
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(content)
        return None

    def handle_request(self):
        server = self.server
        data = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        url = urllib.parse.urlsplit(self.path)
        query = dict(urllib.parse.parse_qsl(url.query))
        authorization = self.headers.get("Authorization")
        server.requests.append((self.command, url.path, authorization, query))

        for (method, part), answer in server.fail.items():
            if method == self.command and part in url.path:
                return self.answer(*answer[:2], **answer[2])
        if url.path == "/token":
            basic = "Basic " + base64.b64encode(b"user:pass:word").decode()
            if authorization not in (None, basic):
                return self.answer(401, b'{"errors":[{"code":"UNAUTHORIZED","message":"wrong password"}]}')
            return self.answer(200, b'{"token":"secret-token"}' if authorization else b'{"access_token":"anonymous"}')
        if url.path.startswith("/storage/"):
            server.blobs[query["digest"]] = data
            return self.answer(201)
        if server.login == "bearer" and authorization != self.TOKEN:
            challenge = f'Bearer realm="http://{server.host}/token",service="test",scope="repository:x:pull"'
            challenge = server.challenge.format(host=server.host) if server.challenge else challenge
            challenge = challenge.split("\n")
            if authorization == "Bearer anonymous":
                return self.answer(403, b'{"errors":[{"code":"DENIED","message":"not\\n allowed"}]}')
            return self.answer(401, WWW_Authenticate=challenge)
        if server.login == "basic" and authorization != "Basic " + base64.b64encode(b"user:pass:word").decode():
            return self.answer(401, WWW_Authenticate='Basic realm="test"')

        path, _, name = url.path.rpartition("/")
        if self.command == "HEAD" and path.endswith("/blobs"):
            return self.answer(200 if name in server.blobs else 404)
        if self.command == "POST" and path.endswith("/blobs/uploads"):
            host = f"http://{server.storage.host}/storage/1?a=b" if server.storage else url.path + "1"
            # An address can also begin at the one of the request
            host = "1" if not server.storage and len(server.blobs) % 2 else host
            return self.answer(202, Location=host)
        if self.command == "PUT" and path.endswith("/blobs/uploads"):
            assert query["digest"] == "sha256:" + hashlib.sha256(data).hexdigest()
            server.blobs[query["digest"]] = data
            return self.answer(201)
        if self.command == "PUT" and path.endswith("/manifests"):
            known = {**server.blobs, **server.manifests, **(server.storage.blobs if server.storage else {})}
            document = json.loads(data)
            for item in document.get("layers", []) + document.get("manifests", []):
                assert item["digest"] in known, "the order is wrong"
            assert self.headers["Content-Type"] == document["mediaType"]
            server.manifests["sha256:" + hashlib.sha256(data).hexdigest()] = data
            server.manifests[path[len("/v2/"):-len("/manifests")] + ":" + name] = data
            subject = document.get("subject") if server.referrers else None
            return self.answer(201, **({"OCI_Subject": subject["digest"]} if subject else {}))
        if self.command == "GET" and path.endswith("/manifests"):
            data = server.manifests.get(path[len("/v2/"):-len("/manifests")] + ":" + name)
            # The registry of Docker does the same
            if data and b'"manifests"' in data and ocre_image.INDEX not in self.headers.get("Accept", ""):
                data = None
            return self.answer(200, data) if data else self.answer(404)
        return self.answer(404)

    do_GET = do_HEAD = do_POST = do_PUT = handle_request


class Push(Test):
    def start(self, **options):
        registry = Registry(**options)
        self.addCleanup(registry.close)
        return registry

    def make(self, name, *arguments):
        path = str(self.directory / "image.tar")
        self.build("-t", name, "-o", path, *(arguments or [self.wasm]))
        return path

    def push(self, *arguments, **options):
        result = self.run_tool("push", *arguments, **options)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.decode()

    def store_login(self, name, **config):
        path = self.directory / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(config))
        return str(path)

    AUTH = base64.b64encode(b"user:pass:word").decode()

    def test_push(self):
        registry = self.start()
        path = self.make(f"{registry.host}/user/hello:1.0")
        image = Image(pathlib.Path(path).read_bytes())
        self.assertEqual(self.push(path), f"{registry.host}/user/hello:1.0@{image.top['digest']}\n")
        self.assertEqual(registry.manifests["user/hello:1.0"], image.blob(image.top))
        self.assertEqual(registry.blobs, {item["digest"]: image.blob(item) for item in
                                          [image.manifest["config"], *image.manifest["layers"]]})

        # Nothing large is sent again. Other names are possible, also with the digest.
        registry.requests.clear()
        names = [f"{registry.host}/a/b:x", f"{registry.host}/c@{image.top['digest']}"]
        self.push(path, *names)
        self.assertEqual({method for method, *_ in registry.requests}, {"HEAD", "PUT"})
        self.assertEqual(registry.manifests["a/b:x"], image.blob(image.top))
        self.assertIn("c:" + image.top["digest"], registry.manifests)

    def test_platforms(self):
        registry = self.start()
        path = self.make(f"{registry.host}/hello:1.0", "--platform", "wasip1/wasm", "--platform",
                         "wasip1/arm=" + self.aot, self.wasm)
        self.push(path)
        index = json.loads(registry.manifests["hello:1.0"])
        self.assertEqual(len(index["manifests"]), 2)
        for item in index["manifests"]:
            self.assertIn(item["digest"], registry.manifests)

    def test_login(self):
        logins = {self.AUTH: True, base64.b64encode(b"user:wrong").decode(): False}
        for kind in ("bearer", "basic"):
            registry = self.start(login=kind)
            path = self.make(f"{registry.host}/user/hello:1.0")
            for auth, works in logins.items():
                with self.subTest(kind=kind, works=works):
                    file = self.store_login(".docker/config.json", auths={registry.host: {"auth": auth}})
                    if works:
                        self.push(path)
                    else:
                        self.fails("answered 401", "push", path)
                    os.remove(file)
        scopes = {query.get("scope") for _, url, _, query in registry.requests if url == "/token"}
        self.assertFalse(scopes)

    def test_login_places(self):
        registry = self.start(login="basic")
        path = self.make(f"{registry.host}/user/hello:1.0")
        self.fails(f"needs a login. Use 'docker login {registry.host}'", "push", path)

        key = registry.host
        self.environment["REGISTRY_AUTH_FILE"] = str(self.directory / "one.json")
        self.environment["XDG_RUNTIME_DIR"] = str(self.directory / "two")
        self.environment["DOCKER_CONFIG"] = str(self.directory / "four")
        for name, key in (("one.json", registry.host), ("two/containers/auth.json", registry.host + "/user"),
                          (".config/containers/auth.json", registry.host + "/user/hello"),
                          ("four/config.json", "https://" + registry.host)):
            with self.subTest(name=name):
                file = self.store_login(name, auths={"other": {"auth": "x"}, key: {"auth": self.AUTH}})
                self.push(path)
                os.remove(file)

        # Another path is another login
        file = self.store_login("one.json", auths={registry.host + "/use": {"auth": self.AUTH}})
        self.fails("needs a login", "push", path)

        # A program that keeps the password
        helper = self.directory / "bin" / "docker-credential-test"
        helper.parent.mkdir()
        helper.write_text('#!/bin/sh\nread -r host\n[ "$1 $host" = "get %s" ] || exit 1\n'
                          'echo \'{"Username":"user","Secret":"pass:word"}\'\n' % registry.host)
        helper.chmod(0o755)
        self.environment["PATH"] = f"{helper.parent}:{self.environment['PATH']}"
        for config in ({"credHelpers": {registry.host: "test"}},
                       {"credsStore": "test", "auths": {registry.host: {}}}):
            self.store_login("one.json", **config)
            self.push(path)
        self.store_login("one.json", credsStore="test")
        self.fails("needs a login", "push", path)

        for config in ({"auths": {registry.host: {"auth": "%"}}}, {"auths": []}, {"credHelpers": {registry.host: "test"}}):
            helper.write_text("#!/bin/sh\nexit 1\n")
            self.store_login("one.json", **config)
            self.fails("cannot be read", "push", path)

    def test_password(self):
        registry = self.start(login="bearer")
        path = self.make(f"{registry.host}/user/hello:1.0")
        self.push("-u", "user", "--password-stdin", path, input=b"pass:word\n")
        token, = [query for _, url, _, query in registry.requests if url == "/token"]
        self.assertEqual(token, {"scope": "repository:user/hello:pull,push", "service": "test"})
        self.fails("answered 401: UNAUTHORIZED wrong password", "push", "-u", "x", "--password-stdin", path, input=b"y")
        self.fails("only possible together", "push", "-u", "x", path)
        self.fails("only possible together", "push", "--password-stdin", path, input=b"")
        # Without a login, a registry can also give a token that is not enough
        self.fails("answered 403: DENIED not? allowed", "push", path)

    def test_other_server(self):
        """The files can be on another server, which must never get the token"""
        storage = self.start()
        registry = self.start(login="bearer", storage=storage)
        self.store_login(".docker/config.json", auths={registry.host: {"auth": self.AUTH}})
        self.push(self.make(f"{registry.host}/user/hello:1.0"))
        self.assertEqual(len(storage.blobs), 2)
        self.assertEqual({authorization for _, _, authorization, _ in storage.requests}, {None})
        self.assertEqual(storage.requests[0][3]["a"], "b")

        # A file that is already there. This redirection is not followed.
        storage.requests.clear()
        registry.fail = {("HEAD", "/blobs/"): (307, b"", {"Location": f"http://{storage.host}/x"})}
        self.push(str(self.directory / "image.tar"))
        self.assertEqual(storage.requests, [])

    def test_failures(self):
        denied = b'{"errors":[{"code":"DENIED","message":"no\\u001b[31m"}]}'
        for request, content, message in (
                (("POST", "/uploads"), denied, "answered 500: DENIED no?[31m"),
                (("PUT", "/uploads"), b"[]", "answered 500"), (("PUT", "/manifests"), b"{", "answered 500")):
            with self.subTest(request=request):
                registry = self.start(fail={request: (500, content, {})})
                self.fails(message, "push", self.make(f"{registry.host}/hello:1.0"))
        registry = self.start(fail={("POST", "/uploads"): (202, b"", {})})
        self.fails("answered 202", "push", self.make(f"{registry.host}/hello:1.0"))
        registry = self.start(login="bearer", fail={("GET", "/token"): (200, b"{}", {})})
        self.fails("gave no token", "push", self.make(f"{registry.host}/hello:1.0"))
        registry.close()
        self.fails("Cannot connect", "push", self.make(f"{registry.host}/hello:1.0"))

    def test_challenges(self):
        """All the ways to write that it needs a login"""
        self.environment["REGISTRY_AUTH_FILE"] = str(self.directory / "one.json")
        for challenge in ("Bearer Realm=http://{host}/token, Service=test", 'bearer realm = "http://{host}/token"',
                          'Negotiate\nBearer realm="http://{host}/token"', 'Negotiate, Bearer realm="http://{host}/token"',
                          'Basic realm="a, b", Bearer realm="http://{host}/token",service="basic"'):
            with self.subTest(challenge=challenge):
                registry = self.start(login="bearer", challenge=challenge)
                self.store_login("one.json", auths={registry.host: {"auth": self.AUTH}})
                self.push(self.make(f"{registry.host}/a:1"))

    def test_identity_token(self):
        """Another way to log in, for which the password is empty"""
        registry = self.start(login="basic")
        path = self.make(f"{registry.host}/a:1")
        self.environment["REGISTRY_AUTH_FILE"] = str(self.directory / "one.json")
        auth = base64.b64encode(b"00000000-0000-0000-0000-000000000000:").decode()
        self.store_login("one.json", auths={registry.host: {"auth": auth, "identitytoken": "secret"}})
        self.fails("is an identity token, which ocre-image cannot use", "push", path)
        helper = self.directory / "docker-credential-test"
        helper.write_text('#!/bin/sh\necho \'{"Username":"<token>","Secret":"secret"}\'\n')
        helper.chmod(0o755)
        self.environment["PATH"] = f"{self.directory}:{self.environment['PATH']}"
        self.store_login("one.json", credHelpers={registry.host: "test"})
        self.fails("is an identity token, which ocre-image cannot use", "push", path)

    def test_proxy(self):
        """Never for a registry on this computer: the password would leave it without encryption"""
        proxy = self.start(login="basic")
        registry = self.start(login="basic")
        self.environment["http_proxy"] = "http://" + proxy.host
        self.push("-u", "user", "--password-stdin", self.make(f"{registry.host}/a:1"), input=b"pass:word\n")
        self.assertEqual(proxy.requests, [])
        # Another one uses it
        self.fails("needs a login", "push", "--plain-http", self.make("registry.example.com/a:1"))
        self.assertEqual(len(proxy.requests), 1)

    def test_wrong_answers(self):
        """One line for the user, and never a token in it"""
        upload, token = ("POST", "/uploads"), ("GET", "/token")
        long = "a" * 70
        cases = [("gave an answer that is not valid", {upload: (202, b"", {"Location": location})}) for location in (
            "/v2/x y", "http://127.0.0.1:port/x", "http://[::1/x", "/v2/\xe4",
            f"http://{long}.example.com/x")]
        cases += [("gave an answer that is not valid", {upload: (answer, b"", {})}) for answer in (
            b"nothing\r\n\r\n", b"HTTP/1.1 500 X\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n",
            b"HTTP/1.1 200 X\r\n" + b"A: b\r\n" * 200 + b"\r\n")]
        cases += [("gave no token", {token: (200, content, {})}) for content in (
            b'{"token":"secret\\nX: y"}', '{"token":"secret\u20ac"}'.encode(), b'{"token":5}', b"[" * 200000,
            # It is valid, but nobody needs so much memory for a token
            b'{"token":"secret-token","more":"' + b"a" * 2000000 + b'"}')]
        # Python on macOS asks the system about this port
        cases += [("not valid|Cannot connect", {upload: (202, b"", {"Location": "http://127.0.0.1:99999/x"})}),
                  ("answered 500", {upload: (500, b"[" * 200000, {})}),
                  ("closed connection", {upload: (b"", b"", {})})]
        for message, fail in cases:
            with self.subTest(fail=str(fail)[:100]):
                registry = self.start(login="bearer", fail=fail)
                result = self.run_tool("push", self.make(f"{registry.host}/a:1"), "-u", "user", "--password-stdin",
                                       input=b"pass:word\n")
                self.assertEqual((result.returncode, result.stderr.count(b"\n")), (1, 1), result.stderr)
                self.assertRegex(result.stderr.decode(), message)
                self.assertNotIn(b"secret", result.stderr)

        # What is after the "?" is often a signature
        location = "file:///etc/hosts?signature=secret"
        registry = self.start(fail={upload: (202, b"", {"Location": location})})
        result = self.run_tool("push", self.make(f"{registry.host}/a:1"))
        self.assertIn(b"at 'file:///etc/hosts'\n", result.stderr)
        self.fails("The password is not valid UTF-8", "push", "-u", "a", "--password-stdin", self.make("a.b/c"),
                   input=b"\xff")
        self.environment["REGISTRY_AUTH_FILE"] = self.write("one.json", b"[" * 200000)
        self.fails("one.json' cannot be read", "push", self.make("a.b/c"))

    def test_encryption(self):
        """Never without it, if nobody said so"""
        registry = ocre_image.Registry("registry.example.com", "a", False, ("user", "password"))
        self.assertEqual(registry.url, "https://registry.example.com")
        with self.assertRaisesRegex(ocre_image.ImageError, "without encryption"):
            registry.request("PUT", "http://registry.example.com/x", b"")
        with self.assertRaisesRegex(ocre_image.ImageError, "without encryption"):
            registry.authorize('Bearer realm="http://auth.example.com/token"')
        # Also if it may be without encryption, the server cannot make us read a file here
        for plain in (False, True):
            registry = ocre_image.Registry("registry.example.com", "a", plain, None)
            with self.assertRaisesRegex(ocre_image.ImageError, "without encryption, at 'file:///etc/hosts"):
                registry.authorize('Bearer realm="file:///etc/hosts"')
        for host, plain in (("localhost:5000", True), ("localhost", True), ("127.0.0.1:1", True),
                            ("localhost.example.com", False), ("127.0.0.1.example.com:5000", False), ("[::1]:5", True),
                            ("127.0.0.256", False), ("127.0.0", False), ("127.0.0.01", False), ("[::2]:5", False)):
            self.assertEqual(ocre_image.Registry(host, "a", False, ("a", "b")).plain_http, plain, host)
        self.assertEqual(ocre_image.Registry("10.0.0.1", "a", True, ("a", "b")).url, "http://10.0.0.1")
        self.assertEqual(ocre_image.Registry("docker.io", "a", False, ("a", "b")).url, "https://registry-1.docker.io")

        # A registry without encryption, on an address where it is expected
        registry = self.start()
        with unittest.mock.patch.object(ocre_image, "is_local", return_value=False):
            other = ocre_image.Registry(registry.host, "a", False, ("a", "b"))
            with self.assertRaisesRegex(ocre_image.ImageError, "use --plain-http"):
                other.request("HEAD", "/v2/")

    def test_files(self):
        """Files that are not from ocre-image, or are damaged"""
        path = self.make("hello:1.0")
        self.fails("has no registry. Give the full name after the file, such as ghcr.io/user/hello:1.0", "push", path)
        self.fails("The image has the digest", "push", path, "127.0.0.1:1/a@sha256:" + "0" * 64)
        self.fails("is not a tar file", "push", self.wasm)
        self.fails("No such file", "push", str(self.directory / "none"))

        files = Image(pathlib.Path(path).read_bytes()).files
        index = json.loads(files["index.json"])
        layer = max((name for name in files), key=lambda name: len(files[name]))

        def change(message, *names, **changes):
            new = {name: content for name, content in {**files, **changes.get("files", {})}.items()
                   if name not in changes.get("without", ())}
            data = ocre_image.tar((name, content, 0o644) for name, content in new.items())
            self.fails(message, "push", self.write("changed.tar", data), *names)

        change("has no index.json", without=["index.json"])
        change("is not in the file", "127.0.0.1:1/a", without=[layer])
        change("is damaged", files={layer: b"other"})
        change("is not a valid image", files={"index.json": b"{"})
        change("is not a valid image", files={"index.json": b"[]"})
        change("is not a valid image", files={"index.json": b'{"manifests":[{}]}'})
        change("is not a valid image", files={"index.json": b"[" * 100000})
        change("has 2 images", "127.0.0.1:1/a", files={"index.json": json.dumps(
            {"schemaVersion": 2, "manifests": index["manifests"] * 2}).encode()})
        for annotations in (None, {}, {"org.opencontainers.image.ref.name": "1.0"},
                            {"io.containerd.image.name": "Hello"}, {"io.containerd.image.name": "sha256:1"}):
            index["manifests"][0]["annotations"] = annotations
            change("has no name", files={"index.json": json.dumps(index).encode()})

        # Fields that are missing or wrong, also in what belongs to an image
        digest = index["manifests"][0]["digest"]

        def add(message, command, entry=None, **manifest):
            data = json.dumps({"subject": {"digest": digest}, **manifest}).encode()
            name = hashlib.sha256(data).hexdigest()
            entry = entry or {"mediaType": ocre_image.MANIFEST, "digest": "sha256:" + name, "size": len(data)}
            data = ocre_image.tar((name, content, 0o644) for name, content in {
                **files, "blobs/sha256/" + name: data, "index.json": json.dumps(
                    {"manifests": [original, entry]}).encode()}.items())
            self.fails(message, *command, self.write("changed.tar", data))

        original = json.loads(files["index.json"])["manifests"][0]
        for command in (["push"], ["serve"], ["store", str(self.directory / "images")]):
            add("is not a valid image", command)
            for size in (None, original["size"] + 1):
                add("is not a valid image", command, {**original, "size": size})
            for media_type in ("a/b\r\nX: y", "a/\u20ac"):
                add("is not a valid image", command, {**original, "mediaType": media_type})
        store = ["store", str(self.directory / "images")]
        add("is not a valid image", store, layers=[], artifactType=ocre_image.BUNDLE)
        # The entry itself is right, but what it is about is not in the file
        original = {**original, "digest": "sha256:" + "0" * 64}
        add("is not a valid image", store, original)

        # Podman writes the full name there
        registry = self.start()
        index["manifests"][0]["annotations"] = {"org.opencontainers.image.ref.name": f"{registry.host}/a/b:2"}
        data = ocre_image.tar((name, content, 0o644) for name, content in {
            **files, "index.json": json.dumps(index).encode()}.items())
        self.push(self.write("podman.tar", data))
        self.assertIn("a/b:2", registry.manifests)


P256, P384, P521 = (("EC", "-pkeyopt", "ec_paramgen_curve:" + curve) for curve in ("P-256", "P-384", "P-521"))


def make_key(directory, name="key", kind=P384, password=None):
    """Returns the path of the private key. The public one has the ending .pem instead."""
    path = directory / f"{name}.key"
    for command in (["genpkey", "-algorithm", *kind, "-out", path],
                    ["pkey", "-in", path, "-pubout", "-out", path.with_suffix(".pem")]):
        subprocess.run(["openssl", *map(str, command)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if password:
        encrypted = subprocess.run(["openssl", "pkey", "-in", str(path), "-aes256", "-passout", f"pass:{password}"],
                                   check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout
        path.write_bytes(encrypted)
    return str(path)


# In the place of cosign, which is large. It signs in the same way, and writes the same file. A test with the real one is
# in the directory of the unit tests of Ocre: tests/unit/ocre/oci/data/make_signatures.py
COSIGN = """#!/bin/sh
set -e
echo "$@" > "$HOME/arguments"
while [ $# -gt 1 ]; do
    case "$1" in
        --key) KEY="$2" ;;
        --bundle) BUNDLE="$2" ;;
    esac
    shift
done
case "$(openssl pkey -in "$KEY" -noout -text)" in
    *P-256*) HASH=sha256 ;;
    *P-384*) HASH=sha384 ;;
    *P-521*) HASH=sha512 ;;
esac
SIGNATURE=$(openssl dgst -$HASH -sign "$KEY" "$1" | openssl base64 -A)
echo "{\\"messageSignature\\":{\\"signature\\":\\"$SIGNATURE\\"}}" > "$BUNDLE"
"""


@unittest.skipUnless(shutil.which("openssl"), "it needs openssl")
class Sign(Test):
    def setUp(self):
        super().setUp()
        self.key = make_key(self.directory)
        self.large = make_key(self.directory, "large", P521)

    def test_build(self):
        plain = self.image(self.wasm)
        self.assertEqual(plain.signatures, [])
        image = self.image("--sign-key", self.key, self.wasm)
        self.assertSigned(image)
        # The signature belongs to the image, and does not change it
        self.assertEqual(image.top, plain.top)
        self.assertEqual(image.names[0], "index.json")
        self.assertFalse(any(b"PRIVATE" in content for content in image.files.values()))
        # With several platforms, it is for all of them
        image = self.image("--sign-key", self.key, "--platform", "wasip1/wasm", "--platform", "wasip1/arm=" + self.aot,
                           self.wasm)
        self.assertEqual(image.top["mediaType"], ocre_image.INDEX)
        self.assertSigned(image)

    def test_several_keys(self):
        """One signature for each, in this order, and each one is complete"""
        other = make_key(self.directory, "other")
        keys = [self.large, self.key, other]
        image = self.image(*[f"--sign-key={key}" for key in keys], self.wasm)
        self.assertEqual(len(image.signatures), 3)
        for position, key in enumerate(keys):
            self.assertSigned(image, key, position)
            for wrong in keys[:position]:
                with self.assertRaises(subprocess.CalledProcessError):
                    self.assertSigned(image, wrong, position)
        self.assertEqual(image.top, self.image(self.wasm).top)

    def test_length_of_signature(self):
        """It says the curve, also if the numbers are smaller than usual"""
        def signature(*sizes):
            numbers = b"".join(b"\2" + bytes([size]) + b"\1" * size for size in sizes)
            return b"\x30" + (b"\x81" if len(numbers) > 127 else b"") + bytes([len(numbers)]) + numbers

        for curve, *sizes in (("P-384", 49, 49), ("P-384", 48, 47), ("P-384", 40, 42), ("P-521", 66, 66), ("P-521", 65, 60),
                              (None, 33, 33), (None, 32, 32), (None, 67, 67), (None, 28, 29)):
            self.assertEqual(ocre_image.curve_of(signature(*sizes)), curve, sizes)
        for wrong in (b"", b"\x30", signature(48, 48)[:-1], signature(48, 48) + b"x", b"\x31" + signature(48, 48)[1:],
                      b"\x30\x81" + signature(48, 48)[1:], b"\x30" * 256):
            self.assertIsNone(ocre_image.curve_of(wrong))

    def with_password(self, name, kind):
        """Returns the status, what the terminal shows, and the image. The password is typed each time that somebody asks
        for it."""
        import fcntl
        import pty
        import termios
        key, encrypted = make_key(self.directory, name, kind), self.directory / f"{name} encrypted.key"
        subprocess.run(["openssl", "pkey", "-in", key, "-aes256", "-passout", "pass:a password", "-out", encrypted],
                       check=True, stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        terminal, end = pty.openpty()
        output = self.directory / f"{name}.tar"
        process = subprocess.Popen([sys.executable, str(PROGRAM), "build", "-t", "a", "-o", str(output), "--sign-key",
                                    str(encrypted), self.wasm], stdin=end, stdout=subprocess.DEVNULL, stderr=end,
                                   env=self.environment, start_new_session=True,
                                   preexec_fn=lambda: fcntl.ioctl(end, termios.TIOCSCTTY, 0))
        os.close(end)
        text, answered = b"", 0
        while True:
            try:
                data = os.read(terminal, 1000)
            except OSError:
                # On Linux, this is the end
                data = b""
            if not data:
                break
            text += data
            if text.count(b"pass phrase for") > answered and text.endswith(b":"):
                os.write(terminal, b"a password\n")
                answered += 1
        os.close(terminal)
        return process.wait(), answered, text.decode(), output

    @unittest.skipUnless(os.name == "posix", "it needs a terminal")
    def test_password_of_a_script(self):
        """Nobody has to type it, also for several images and with a key that has to sign twice"""
        keys = [make_key(self.directory, name, kind, "a password") for name, kind in (("key", P384), ("large", P521))]
        paths = [str(self.directory / f"{name}.tar") for name in ("a", "b")]
        for path in paths:
            self.build("-t", "a", "-o", path, self.wasm)
        options = [word for key in keys for word in ("--sign-key", key)]
        self.environment["OCRE_IMAGE_KEY_PASSWORD"] = "wrong"
        result = self.run_tool("sign", *options, *paths)
        self.assertEqual(result.returncode, 1)
        # The first lines are from openssl
        self.assertIn(b"'openssl' did not sign the image", result.stderr)
        self.environment["OCRE_IMAGE_KEY_PASSWORD"] = "a password"
        result = self.run_tool("sign", *options, *paths)
        self.assertEqual((result.returncode, result.stderr), (0, b""))
        for path in paths:
            self.assertEqual(len(Image(pathlib.Path(path).read_bytes()).signatures), 2)

    def test_password(self):
        """openssl asks for it. Once for the default type, and nobody knows before that the other one needs another hash."""
        status, answered, text, output = self.with_password("key", P384)
        self.assertEqual((status, answered), (0, 1), text)
        self.assertSigned(Image(output.read_bytes()))
        self.assertNotIn("Note", text)
        status, answered, text, output = self.with_password("large", P521)
        self.assertEqual((status, answered), (0, 2), text)
        self.assertSigned(Image(output.read_bytes()), self.large)
        self.assertIn("Note: The key is of the type P-521", text)
        status, answered, text, output = self.with_password("small", P256)
        self.assertEqual((status, answered), (1, 1), text)
        self.assertIn("It has to be of the type ECDSA P-384 or P-521", text)
        self.assertFalse(output.exists())

    def use_cosign(self):
        programs = self.directory / "bin"
        programs.mkdir()
        (programs / "cosign").write_text(COSIGN)
        (programs / "cosign").chmod(0o755)
        self.environment["PATH"] = f"{programs}:{self.environment['PATH']}"
        return programs

    def test_cosign(self):
        programs = self.use_cosign()
        image = self.image("--sign-with", "cosign", "--sign-key", self.key, "--sign-key", self.large, self.wasm)
        self.assertSigned(image)
        self.assertSigned(image, self.large, 1)
        self.fails("It has to be of the type ECDSA P-384 or P-521. To create one: openssl genpkey", "build", "-t", "a",
                   "-o", "x.tar", "--sign-with", "cosign", "--sign-key", make_key(self.directory, "small", P256), self.wasm)
        # Nothing goes to the public log
        self.assertIn("--tlog-upload=false", (self.directory / "arguments").read_text())
        for script in ("#!/bin/sh\n", COSIGN.replace("messageSignature", "other")):
            (programs / "cosign").write_text(script)
            self.fails("cannot read the signature of cosign", "build", "-t", "a", "-o", "x.tar", "--sign-with", "cosign",
                       "--sign-key", self.key, self.wasm)

    def test_address_of_key(self):
        """It is not a file next to the file with the options"""
        script = self.directory / "bin" / "cosign"
        script.parent.mkdir()
        script.write_text('#!/bin/sh\necho "$@" > "$HOME/arguments"\nexit 1\n')
        script.chmod(0o755)
        self.environment["PATH"] = f"{script.parent}:{self.environment['PATH']}"
        for key, expected in (("pkcs11:token=a;slot-id=1", "pkcs11:token=a;slot-id=1"), ("env://KEY", "env://KEY"),
                              ("a.key", str(self.directory / "a.key"))):
            path = self.write("a.toml", b'tag = "a"\nprogram = "hello.wasm"\nsign-with = "cosign"\nsign-key = "%s"' %
                              key.encode())
            self.fails("did not sign", "build", "--from", path)
            self.assertIn(f"--key {expected} ", (self.directory / "arguments").read_text())

    def test_errors(self):
        output = self.directory / "a.tar"
        build = ("build", "-t", "a", "-o", str(output), self.wasm)
        build = (*build[:-1], "--sign-key")
        for name, kind in (("small", P256), ("rsa", ("RSA",)), ("other", ("EC", "-pkeyopt", "ec_paramgen_curve:P-224"))):
            with self.subTest(name):
                key = make_key(self.directory, name, kind)
                self.fails(f"The key '{key}' cannot sign images. It has to be of the type ECDSA P-384 or P-521. To create "
                           "one: openssl genpkey -algorithm EC", *build, key, self.wasm)
        # The first one is right, but then the image would only have a part of its signatures
        self.fails("cannot sign images", *build, self.key, *build[-1:], key, self.wasm)
        self.fails(f"--sign-key: '{self.key}' is there twice", *build, self.key, *build[-1:], self.key, self.wasm)
        self.fails("The limit of Ocre is 8 signatures", *build[:-1], *[f"--sign-key=key{i}" for i in range(9)], self.wasm)
        # openssl says the reason before
        result = self.run_tool(*build, str(self.directory / "none"), self.wasm)
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stderr.decode().endswith("\nocre-image: 'openssl' did not sign the image\n"), result.stderr)
        self.fails("--sign-with needs --sign-key", "build", "-t", "a", "-o", str(output), "--sign-with", "openssl",
                   self.wasm)
        self.environment["PATH"] = str(self.directory)
        self.fails("There is no program 'openssl', which has to sign the image", *build, self.key, self.wasm)
        self.assertFalse(output.exists())

    def test_command_in_message(self):
        """What it tells the user to do works, also with the openssl of macOS"""
        with self.assertRaises(ocre_image.ImageError) as raised:
            ocre_image.make_signature("openssl", make_key(self.directory, "small", P256), b"data")
        command = str(raised.exception).partition("To create one: ")[2].split()
        for program in {shutil.which("openssl"), "/usr/bin/openssl"}:
            if not os.path.exists(program):
                continue
            # openssl also opens the terminal if it has the password, and on macOS it does not work if this is a socket
            subprocess.run([program, *command[1:], "-pass", "pass:a password"], cwd=self.directory, check=True,
                           stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            key = self.directory / "new.key"
            self.assertIn(b"ENCRYPTED", key.read_bytes())
            text = subprocess.run(["openssl", "pkey", "-in", key, "-passin", "pass:a password", "-pubout", "-text_pub"],
                                  check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout
            # Some programs do not read a key that has all the numbers of the curve instead of its name
            self.assertIn(b"NIST CURVE: P-384", text)

    def test_sign_files(self):
        """An image that is already in a file, also one of another program"""
        paths = [str(self.directory / name) for name in ("a.tar", "b.tar")]
        self.build("-t", "a:1", "-o", paths[0], "--platform", "wasip1/wasm", "--platform", "wasip1/arm=" + self.aot,
                   self.wasm)
        self.build("-t", "b:1", "-o", paths[1], self.wasm)
        before = [Image(pathlib.Path(path).read_bytes()) for path in paths]
        result = self.run_tool("sign", "--sign-key", self.key, "--sign-key", self.large, *paths)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.decode().split(), [image.top["digest"] for image in before])
        for path, old in zip(paths, before):
            image = Image(pathlib.Path(path).read_bytes())
            self.assertEqual(image.top, old.top)
            self.assertEqual({name: image.files[name] for name in old.files if name != "index.json"},
                             {name: data for name, data in old.files.items() if name != "index.json"})
            # A board gets the small files first
            self.assertEqual(image.names[:2], ["index.json", "oci-layout"])
            self.assertEqual(len(image.files[image.names[-1]]), max(map(len, old.files.values())))
            self.assertEqual(len(image.signatures), 2)
            self.assertSigned(image)
            self.assertSigned(image, self.large, 1)

        # More of them are added, up to the limit
        self.use_cosign()
        other = make_key(self.directory, "other")
        for _ in range(6):
            result = self.run_tool("sign", "--sign-with", "cosign", "--sign-key", other, paths[0])
            self.assertEqual(result.returncode, 0, result.stderr)
        image = Image(pathlib.Path(paths[0]).read_bytes())
        self.assertEqual(len(image.signatures), 8)
        self.assertSigned(image)
        self.assertSigned(image, other, 7)
        content = [pathlib.Path(path).read_bytes() for path in paths]
        self.fails("The limit of Ocre is 8 signatures", "sign", "--sign-key", other, paths[1], paths[0])
        self.fails("is not a tar file", "sign", "--sign-key", other, paths[1], self.wasm)
        self.fails("cannot sign images", "sign", "--sign-key", self.key, "--sign-key",
                   make_key(self.directory, "small", P256), paths[1])
        self.assertEqual([pathlib.Path(path).read_bytes() for path in paths], content)
        self.assertEqual(self.run_tool("sign", paths[0]).returncode, 2)

    def test_from_file(self):
        path = self.write("a.toml", b'tag = "a:1"\nprogram = "hello.wasm"\nsign-key = "key.key"\nsign-with = "openssl"')
        self.assertSigned(Image(self.build("--from", path).stdout))
        path = self.write("list.toml", b'tag = "a:1"\nprogram = "hello.wasm"\nsign-key = ["key.key", "large.key"]')
        # The one of the command line is added
        image = Image(self.build("--from", path, "--sign-key", make_key(self.directory, "other")).stdout)
        self.assertEqual(len(image.signatures), 3)
        self.assertSigned(image)
        self.assertSigned(image, self.large, 1)
        self.fails("'sign-key' has to be a list of strings", "build", "--from",
                   self.write("d.toml", b'tag = "a:1"\nprogram = "hello.wasm"\nsign-key = [1]'))
        path = self.write("b.toml", b'tag = "a:1"\nprogram = "hello.wasm"\nsign_key = "key.key"')
        self.fails("there is no setting 'sign_key'", "build", "--from", path)
        path = self.write("c.toml", b'tag = "a:1"\nprogram = "hello.wasm"\nsign-key = "key.key"\nsign-with = "gpg"')
        self.fails("'sign-with' is openssl or cosign", "build", "--from", path)

    def test_store(self):
        path, images = str(self.directory / "a.tar"), self.directory / "images"
        self.build("-t", "hello", "-o", path, "--sign-key", self.key, "--sign-key", self.large, self.wasm)
        self.run_tool("store", str(images), path)
        stored, = images.glob("sha256-*/signature")
        image = Image(pathlib.Path(path).read_bytes())
        self.assertEqual(stored.read_bytes(), b"".join(
            image.blob(image.json(signature)["layers"][0]) + b"\0" for signature in image.signatures))
        self.assertEqual(stored.read_bytes().count(b"\0"), 2)
        # The same, without the file in between. Each signature is a new one.
        other = self.directory / "other"
        self.build("-t", "hello", "--output-storage", str(other), "--sign-key", self.key, self.wasm)
        stored, = other.glob("sha256-*/signature")
        self.assertIn(b"dsseEnvelope", stored.read_bytes())

    def push(self, **options):
        registry = Registry(**options)
        self.addCleanup(registry.close)
        path = str(self.directory / "image.tar")
        self.build("-t", f"{registry.host}/a/b:1", "-o", path, "--sign-key", self.key, "--sign-key", self.large, self.wasm)
        result = self.run_tool("push", path)
        self.assertEqual(result.returncode, 0, result.stderr)
        return registry, Image(pathlib.Path(path).read_bytes()), path

    def test_push(self):
        registry, image, _ = self.push(referrers=True)
        self.assertEqual(registry.manifests["a/b:1"], image.blob(image.top))
        self.assertEqual(len(image.signatures), 2)
        for entry in image.signatures:
            self.assertEqual(registry.manifests["a/b:" + entry["digest"]], image.blob(entry))
        tag = "a/b:" + image.top["digest"].replace(":", "-")
        self.assertNotIn(tag, registry.manifests)

    def test_push_to_old_registry(self):
        registry, image, path = self.push()
        tag = "a/b:" + image.top["digest"].replace(":", "-")
        index = json.loads(registry.manifests[tag])
        self.assertEqual([(entry["digest"], entry["artifactType"]) for entry in index["manifests"]],
                         [(signature["digest"], ocre_image.BUNDLE) for signature in image.signatures])
        self.assertEqual(len(index["manifests"]), 2)
        # Again, the list does not change. Another signature is added, and the first one stays.
        self.assertEqual(self.run_tool("push", path).returncode, 0)
        self.assertEqual(json.loads(registry.manifests[tag]), index)
        self.build("-t", f"{registry.host}/a/b:1", "-o", path, "--sign-key", make_key(self.directory, "other"), self.wasm)
        self.assertEqual(self.run_tool("push", path).returncode, 0)
        entries = json.loads(registry.manifests[tag])["manifests"]
        self.assertEqual(entries[:2], index["manifests"])
        self.assertEqual(len(entries), 3)
        # Something else is there. It must not be lost.
        for content in (b'{"manifests":{}}', b'{"mediaType":"x","manifests":[]}'):
            registry.manifests[tag] = content
            self.fails("has a list of the signatures that is not valid", "push", path)
            self.assertEqual(registry.manifests[tag], content)
        registry.manifests[tag] = b"[]"
        self.fails("has a list of the signatures that is not valid", "push", path)
        self.assertEqual(registry.manifests[tag], b"[]")
        registry.fail[("GET", "/manifests/")] = (500, b"", {})
        self.fails("The list of the signatures cannot be read", "push", path)


class Serve(Test):
    def start(self, *arguments, stderr=subprocess.DEVNULL):
        process = subprocess.Popen([sys.executable, "-u", str(PROGRAM), "serve", "--address", "127.0.0.1", "--port", "0",
                                    *arguments], stdout=subprocess.PIPE, stderr=stderr, text=True)

        def stop():
            process.terminate()
            process.communicate()

        self.addCleanup(stop)
        return process

    def get(self, url, method="GET"):
        try:
            with urllib.request.urlopen(urllib.request.Request("http://" + url, method=method), timeout=60) as answer:
                return answer.status, answer.headers, answer.read()
        except urllib.error.HTTPError as answer:
            with answer:
                return answer.code, answer.headers, answer.read()

    def test_serve(self):
        paths = [str(self.directory / name) for name in ("a.tar", "b.tar", "c.tar")]
        self.build("-t", "ghcr.io/user/hello:1.0", "-o", paths[0], "--platform", "wasip1/wasm", "--platform",
                   "wasip1/arm=" + self.aot, self.wasm)
        self.build("-t", "ghcr.io/user/hello:2.0", "-o", paths[1], self.wasm)
        self.build("-t", "local", "-o", paths[2], self.wasm)
        process = self.start(*paths)
        lines = [process.stdout.readline() for _ in range(3)]
        names = [re.fullmatch(r"ocre pull --plain-http (127\.0\.0\.1:\d+)/(\S+)\n", line).groups() for line in lines]
        host = names[0][0]
        self.assertEqual([name for _, name in names], ["user/hello:1.0", "user/hello:2.0", "local:latest"])

        status, _, content = self.get(f"{host}/v2/")
        self.assertEqual((status, content), (200, b"{}"))
        self.assertEqual(json.loads(self.get(f"{host}/v2/user/hello/tags/list")[2]),
                         {"name": "user/hello", "tags": ["1.0", "2.0"]})

        # Everything that a client needs
        image = Image(pathlib.Path(paths[0]).read_bytes())
        waiting = [("1.0", image.top)]
        while waiting:
            name, item = waiting.pop()
            document = image.blob(item)
            is_manifest = "manifest" in item["mediaType"] or "index" in item["mediaType"]
            url = f"{host}/v2/user/hello/{'manifests' if is_manifest else 'blobs'}/{name}"
            status, headers, content = self.get(url)
            self.assertEqual((status, content), (200, document))
            self.assertEqual(headers["Docker-Content-Digest"], item["digest"])
            self.assertEqual(headers["Content-Type"], item["mediaType"] if is_manifest else "application/octet-stream")
            status, headers, content = self.get(url, "HEAD")
            self.assertEqual((status, content, headers["Content-Length"]), (200, b"", str(len(document))))
            if is_manifest:
                document = json.loads(document)
                waiting += [(child["digest"], child) for child in document.get("manifests", []) +
                            document.get("layers", []) + ([document["config"]] if "config" in document else [])]

        for path in ("", "v2/other/manifests/1.0", "v2/user/hello/manifests/3.0", "v2/user/hello/tags/x",
                     "v2/user/hello/blobs/sha256:" + "0" * 64, "v2/user/hello/blobs/..%2f..%2fetc%2fpasswd",
                     "v2/other/referrers/" + image.top["digest"]):
            with self.subTest(path=path):
                self.assertEqual(self.get(f"{host}/{path}")[0], 404)
        self.assertEqual(self.get(f"{host}/v2/user/hello/blobs/uploads/", "POST")[0], 501)

        # The port is used now
        self.fails("Choose another one with --port", "serve", "--address", "127.0.0.1", "--port", host.split(":")[1],
                   paths[0])

    @unittest.skipUnless(shutil.which("openssl"), "it needs openssl")
    def test_signature(self):
        path = str(self.directory / "a.tar")
        self.build("-t", "ghcr.io/user/hello:1.0", "-o", path, "--sign-key", make_key(self.directory), self.wasm)
        image = Image(pathlib.Path(path).read_bytes())
        process = self.start(path)
        host = re.search(r"127\.0\.0\.1:\d+", process.stdout.readline())[0]
        status, headers, content = self.get(f"{host}/v2/user/hello/referrers/{image.top['digest']}?artifactType=x")
        self.assertEqual((status, headers["Content-Type"]), (200, ocre_image.INDEX))
        entry, = json.loads(content)["manifests"]
        self.assertEqual(entry["artifactType"], ocre_image.BUNDLE)
        self.assertEqual(self.get(f"{host}/v2/user/hello/manifests/{entry['digest']}")[2],
                         image.blob(image.signatures[0]))
        # An image without a signature has an empty list
        content = self.get(f"{host}/v2/user/hello/referrers/{entry['digest']}")[2]
        self.assertEqual(json.loads(content)["manifests"], [])

    def test_client_that_is_gone(self):
        """One line in the log, and the next client gets its answer"""
        path = str(self.directory / "a.tar")
        self.build("-t", "a", "-o", path, self.wasm)
        with open(self.directory / "log", "wb") as log:
            process = self.start(path, stderr=log)
        host, port = re.search(r"(127\.0\.0\.1):(\d+)", process.stdout.readline()).groups()
        with socket.create_connection((host, int(port)), timeout=60) as client:
            client.sendall(b"GET http://[::1/v2/ HTTP/1.1\r\n\r\n")
            self.assertIn(b" 404 ", client.recv(100))
            # Closing it in this way is an error for the server, which waits for the next request
            client.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        # The order is certain only after the server has seen it
        for _ in range(600):
            text = (self.directory / "log").read_text()
            if "Connection reset" in text:
                break
            time.sleep(0.1)
        self.assertRegex(text, r"(?m)^127\.0\.0\.1: .*Connection reset")
        self.assertNotIn("Traceback", text)
        self.assertEqual(self.get(f"{host}:{port}/v2/")[0], 200)

    def test_errors(self):
        path = str(self.directory / "a.tar")
        other = str(self.directory / "b.tar")
        self.build("-t", "ghcr.io/user/hello:1.0", "-o", path, self.wasm)
        self.build("-t", "docker.io/user/hello:1.0", "-o", other, self.wasm, "x")
        self.fails("Two images have the name user/hello:1.0", "serve", path, other)
        for port in ("65536", "-1"):
            self.fails(f"Cannot use the port {port}: it is not from 0 to 65535", "serve", "--port", port, path)
        files = Image(pathlib.Path(path).read_bytes()).files
        files["index.json"] = b'{"schemaVersion":2,"manifests":[]}'
        data = ocre_image.tar((name, content, 0o644) for name, content in files.items())
        self.fails("have no names", "serve", self.write("c.tar", data))

    def test_own_address(self):
        self.assertRegex(ocre_image.own_address(), r"^\d+\.\d+\.\d+\.\d+$")


class Main(Test):
    def test_interrupted(self):
        with unittest.mock.patch.object(ocre_image, "command_push", side_effect=KeyboardInterrupt), \
                contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(ocre_image.main(["push", "x"]), 130)


@unittest.skipUnless(shutil.which("cmake"), "it needs CMake")
class CMakeFunction(Test):
    """The function in ocre_image.cmake, with a program that is already there, so without a compiler"""

    def cmake(self, call, generator="Unix Makefiles"):
        """Returns the output if it fails"""
        source = self.directory / "a source (x)"
        source.mkdir(exist_ok=True)
        shutil.copy(self.wasm, source / "hello.wasm")
        (source / "CMakeLists.txt").write_text(
            f"cmake_minimum_required(VERSION 3.20.0)\nproject(test NONE)\ninclude({TOOLS.parent}/ocre_image.cmake)\n"
            "add_executable(hello.wasm IMPORTED)\nset_target_properties(hello.wasm PROPERTIES IMPORTED_LOCATION "
            f"\"${{CMAKE_CURRENT_SOURCE_DIR}}/hello.wasm\")\n{call}\n")
        shutil.rmtree(source / "a build", ignore_errors=True)
        result = subprocess.run(["cmake", "-G", generator, "-S", str(source), "-B", str(source / "a build")],
                                env=self.environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return result.stdout.decode() if result.returncode else self.make(source)

    def make(self, source):
        result = subprocess.run(["cmake", "--build", str(source / "a build"), "-j2"], env=self.environment,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return result.stdout.decode() if result.returncode else None

    def test_values(self):
        """They arrive as they are, also what has a meaning for a list of CMake, for a shell or for Make"""
        self.assertIsNone(self.cmake(r"""set(IMAGE_NAME other)
            set(IMAGE_OUTPUT other)
            ocre_image(TARGET hello.wasm NAME a NEEDS "a:/a=null,about=x; y"
            "b:/b=null,about=x\\, y" ENV "A=1;2" "B=" "C=\"q\" \$HOME `x` %" OPTIONS --description ""
            CMD "$<1:b>c" "$<$<1:" "" "a b" "[x" "y]" "p;q" "" ENV NAME x "\${Y}" "" "a]==]b" "]==" "]===]==]" "]=")"""))
        config = Image((self.directory / "a source (x)/a build/hello.tar").read_bytes()).config["config"]
        self.assertEqual(config["Cmd"], ["$<1:b>c", "$<$<1:", "", "a b", "[x", "y]", "p;q", "", "ENV", "NAME", "x", "${Y}", "",
                                         "a]==]b", "]==", "]===]==]", "]="])
        self.assertEqual(config["Env"], ["A=1;2", "B=", "C=\"q\" $HOME `x` %"])
        self.assertEqual(config["Labels"], {
            "org.opencontainers.image.description": "", "org.project-ocre.need.a": "/a=null,about=x; y",
            "org.project-ocre.need.b": "/b=null,about=x\\, y"})
        # The same name in directories that are not there yet, also of another CMakeLists.txt, and similar names
        (self.directory / "a source (x)/sub").mkdir()
        (self.directory / "a source (x)/sub/CMakeLists.txt").write_text(
            "ocre_image(TARGET hello.wasm NAME c OUTPUT app.tar)\n")
        outputs = {"x/an image.tar": "a:latest", "x/an_image.tar": "b:latest", "app.tar": "d:latest"}
        self.assertIsNone(self.cmake("set_target_properties(hello.wasm PROPERTIES IMPORTED_GLOBAL TRUE)\n"
                                     "add_subdirectory(sub)\n" + "\n".join(
                                         f'ocre_image(TARGET hello.wasm NAME {name} OUTPUT "{output}")'
                                         for output, name in outputs.items())))
        for output, name in {**outputs, "sub/app.tar": "c:latest"}.items():
            image = Image((self.directory / "a source (x)/a build" / output).read_bytes())
            self.assertEqual(image.top["annotations"]["io.containerd.image.name"], name)
        # For CMake, this is also a value that is false
        self.assertIsNone(self.cmake("ocre_image(TARGET hello.wasm NAME off OUTPUT off OPTIONS --version $<1:1.0>)"))
        image = Image((self.directory / "a source (x)/a build/off").read_bytes())
        self.assertEqual(image.config["config"]["Labels"], {"org.opencontainers.image.version": "1.0"})

    def check_files(self, generator):
        """The image is made again if one of its files changes, is added or is removed, and only then"""
        source = self.directory / "a source (x)"
        (source / "web/a b").mkdir(parents=True)
        (source / "web/a b/c d").write_bytes(b"1")
        # A path that is not absolute begins where CMakeLists.txt is
        self.assertIsNone(self.cmake("ocre_image(TARGET hello.wasm NAME a OPTIONS --file /web=web)", generator))
        output = source / "a build/hello.tar"

        def change_file():
            (source / "web/a b/c d").write_bytes(b"22")

        def change_program():
            (source / "hello.wasm").write_bytes(WASM + b"other")

        for change in (None, change_file, (source / "web/new").touch, (source / "web/a b/new").touch,
                       (source / "web/new").unlink, change_program):
            with self.subTest(change=change):
                # Everything is old, so what the change does is newer than the image
                for path in [source / "hello.wasm", source / "web", *(source / "web").rglob("*")]:
                    os.utime(path, (time.time() - 100,) * 2)
                before = output.read_bytes()
                changed = output.stat().st_mtime_ns
                if change:
                    change()
                self.assertIsNone(self.make(source))
                self.assertEqual(output.stat().st_mtime_ns != changed, bool(change))
                self.assertEqual(output.read_bytes() != before, bool(change))

    def test_wasi_sdk(self):
        """The one of the environment. Nothing is downloaded: all of them are only a file."""
        repository, source, shell = (self.directory / name for name in ("repository", "source", "shell"))
        other = repository / ".wasi-sdk"
        for directory in (source / "sdk", *(other / f"wasi-sdk-29.0-{host}" for host in (
                "x86_64-linux", "arm64-linux", "x86_64-macos", "arm64-macos"))):
            (directory / "share/cmake").mkdir(parents=True)
            (directory / "share/cmake/wasi-sdk.cmake").touch()
        shell.mkdir()
        shutil.copy(TOOLS.parent / "wasi_sdk.cmake", repository)
        (source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20.0)\nproject(test NONE)\ninclude(../repository/wasi_sdk.cmake)\n")

        def find(value, *command, cwd=source):
            """PWD is the directory of the shell that has started a program, and this has started CMake in another one"""
            result = subprocess.run(["cmake", *map(str, command)], cwd=cwd, env={
                **self.environment, "WASI_SDK_PATH": value, "PWD": str(shell)}, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, text=True)
            self.assertEqual(result.returncode, 0, result.stdout)
            return pathlib.Path(re.search("Using the WASI SDK in (.*)", result.stdout)[1]).resolve()

        self.assertEqual(find("sdk", "."), (source / "sdk").resolve())
        # An empty one is the same as none
        self.assertIn(find("", "."), [pathlib.Path("/opt/wasi-sdk").resolve(), *other.resolve().iterdir()])
        # The build configures again, in its own directory
        for number, start in enumerate((source, shell)):
            if start == shell:
                (source / "sdk").rename(shell / "sdk")
            build = self.directory / f"build{number}"
            self.assertEqual(find("sdk", "-S", source, "-B", build, cwd=start), (start / "sdk").resolve())
            os.utime(source / "CMakeLists.txt", (time.time() + 100 * (number + 1),) * 2)
            self.assertEqual(find("sdk", "--build", build, cwd=shell), (start / "sdk").resolve())
        # Another one in the environment replaces it
        (shell / "sdk").rename(shell / "new")
        self.assertEqual(find("new", build, cwd=shell), (shell / "new").resolve())

    def test_files_with_make(self):
        self.check_files("Unix Makefiles")

    @unittest.skipUnless(shutil.which("ninja"), "it needs Ninja")
    def test_files_with_ninja(self):
        self.check_files("Ninja")


@unittest.skipUnless(shutil.which("cmake") and (WASI_SDK / "share/cmake/wasi-sdk.cmake").exists(),
                     "it needs CMake and the WASI SDK")
class CMake(Test):
    def cmake(self, call):
        (self.directory / "main.c").write_text("int main(void)\n{\n\treturn 0;\n}\n")
        (self.directory / "CMakeLists.txt").write_text(
            f"cmake_minimum_required(VERSION 3.20.0)\ninclude({TOOLS.parent}/ocre.cmake)\nproject(test)\n"
            f"add_executable(hello.wasm main.c)\n{call}\n")
        build = self.directory / "build"
        shutil.rmtree(build, ignore_errors=True)
        environment = {**self.environment, "WASI_SDK_PATH": str(WASI_SDK)}
        for command in (["cmake", "-S", str(self.directory), "-B", str(build)], ["cmake", "--build", str(build)]):
            result = subprocess.run(command, env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if result.returncode:
                return result.stdout.decode()
        return build

    def test_all(self):
        build = self.cmake('ocre_image(TARGET hello.wasm NAME ghcr.io/user/hello:1.0 NEEDS "led:/dev/led=pin,out" '
                           '"net:/dev/network=network,about=a b" ENV "A=b c" OPTIONS --version 1.0 '
                           'CMD --port 80 NAME x)')
        self.assertIsInstance(build, pathlib.Path, build)
        image = Image((build / "hello.tar").read_bytes())
        self.assertEqual(image.top["annotations"]["io.containerd.image.name"], "ghcr.io/user/hello:1.0")
        config = image.config["config"]
        self.assertEqual(config["Entrypoint"], ["/hello.wasm"])
        self.assertEqual(config["Cmd"], ["--port", "80", "NAME", "x"])
        self.assertEqual(config["Env"], ["A=b c"])
        self.assertEqual(config["Labels"], {
            "org.opencontainers.image.version": "1.0", "org.project-ocre.need.led": "/dev/led=pin,out",
            "org.project-ocre.need.net": "/dev/network=network,about=a b"})
        # It is made again if the program changes, and only then
        before = (build / "hello.tar").stat().st_mtime_ns
        subprocess.run(["cmake", "--build", str(build)], check=True, stdout=subprocess.DEVNULL)
        self.assertEqual((build / "hello.tar").stat().st_mtime_ns, before)
        (self.directory / "main.c").write_text("int main(void)\n{\n\treturn 1;\n}\n")
        subprocess.run(["cmake", "--build", str(build)], check=True, stdout=subprocess.DEVNULL)
        self.assertNotEqual(Image((build / "hello.tar").read_bytes()).top["digest"], image.top["digest"])

    def test_output(self):
        build = self.cmake("ocre_image(TARGET hello.wasm NAME hello OUTPUT other.tar)")
        self.assertIsInstance(build, pathlib.Path, build)
        self.assertEqual(Image((build / "other.tar").read_bytes()).config["config"],
                         {"Entrypoint": ["/hello.wasm"], "WorkingDir": "/"})

    def test_errors(self):
        self.assertIn("needs TARGET and NAME", self.cmake("ocre_image(NAME hello)"))
        self.assertIn("does not know 'NEED'", self.cmake("ocre_image(TARGET hello.wasm NEED x NAME hello)"))
        self.assertIn("The protocols are", self.cmake("ocre_image(TARGET hello.wasm NAME hello NEEDS a:/a=gpio)"))


@unittest.skipUnless(shutil.which("openssl"), "it needs openssl")
class PublishImages(Test):
    """The program that signs the images of this repository, with a registry in memory"""

    COMMIT = "c" * 40
    # Each program writes its command to the file "log", and says what the files of the test have
    PROGRAMS = {
        "gh": """#!/bin/sh
echo "gh $*" >> "$HOME/log"
case "$1 $2" in
    "run list") cat "$HOME/runs" ;;
    "run download") while [ "$1" != --dir ]; do shift; done; cp "$HOME"/images/* "$2" ;;
    "attestation verify") ! grep -q "$(basename "$3")" "$HOME/foreign" ;;
esac
""",
        "skopeo": """#!/bin/sh
echo "skopeo $*" >> "$HOME/log"
case "$*" in
    list-tags*) cat "$HOME/tags" ;;
    *--config*) cat "$HOME/config" ;;
    *) cat "$HOME/digest" ;;
esac
""",
        # An image has a signature if the registry has one that names it
        "cosign": """#!/bin/sh
echo "cosign $*" >> "$HOME/log"
grep -q "${5#*@}" "$HOME/signed"
"""}

    def setUp(self):
        super().setUp()
        self.registry = Registry(referrers=True)
        self.addCleanup(self.registry.close)
        self.make_images("edge")
        self.keys = {name: make_key(self.directory, f"ocre-images-{name}", curve, f"secret-{name}")
                     for name, curve in (("p384", P384), ("p521", P521))}
        programs = self.directory / "bin"
        programs.mkdir()
        for name, text in self.PROGRAMS.items():
            (programs / name).write_text(text)
            (programs / name).chmod(0o755)
        self.environment["PATH"] = f"{programs}:{self.environment['PATH']}"
        self.write("runs", json.dumps([{"databaseId": 7, "headSha": self.COMMIT}]).encode())
        self.write("tags", b'{"Tags": ["edge", "main"]}')
        self.write("config", b'{"config": {}}')
        for name in ("log", "foreign", "signed", "digest"):
            self.write(name, b"")
        spec = importlib.util.spec_from_file_location("publish_images", TOOLS / "publish_images.py")
        self.program = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.program)
        self.program.IMAGES = f"{self.registry.host}/a/"
        self.answer = "y"

    def make_images(self, tag):
        images = self.directory / "images"
        images.mkdir(exist_ok=True)
        self.digests = {}
        for name in ("one", "two"):
            path = images / f"{name}.tar"
            self.build("-t", f"{self.registry.host}/a/{name}:{tag}", "-o", str(path), self.wasm, name)
            self.digests[name] = Image(path.read_bytes()).top["digest"]

    def publish(self, *arguments, passwords=("secret-p384", "secret-p521")):
        """Returns the output, and why it has stopped"""
        passwords = list(passwords)
        pushed = self.program.push

        def push(image, name):
            pushed(image, name)
            # What cosign finds from now on
            with open(self.directory / "signed", "a", encoding="utf-8") as file:
                file.write(image.digest + "\n")
        output = io.StringIO()
        error = None
        with unittest.mock.patch.object(self.program, "push", push), \
                unittest.mock.patch.object(self.program.getpass, "getpass", lambda prompt: passwords.pop(0)), \
                unittest.mock.patch("builtins.input", lambda prompt: self.answer), \
                unittest.mock.patch.dict(os.environ, self.environment, clear=True), \
                unittest.mock.patch.object(sys, "argv", ["publish_images.py", "--keys", str(self.directory), *arguments]), \
                contextlib.redirect_stdout(output):
            try:
                self.program.main()
            except SystemExit as stop:
                error = str(stop)
        self.assertEqual(passwords, [], error)
        self.assertNotIn("secret-", output.getvalue() + (self.directory / "log").read_text())
        return output.getvalue(), error

    def uploads(self, name):
        """The tags, and "digest" for the image without a tag, and "signature", with the order of the uploads"""
        names = [path.rpartition("/")[2] for method, path, *_ in self.registry.requests
                 if method == "PUT" and path.startswith(f"/v2/a/{name}/manifests/")]
        return ["digest" if item == self.digests[name] else "signature" if item.startswith("sha256:") else item
                for item in names]

    def tags(self, name):
        """The ones that were uploaded, with their order"""
        return [item for item in self.uploads(name) if item not in ("digest", "signature")]

    def signatures(self, name):
        found = [json.loads(data) for path, data in self.registry.manifests.items() if path.startswith("sha256:")]
        return [item for item in found if item.get("subject", {}).get("digest") == self.digests[name]]

    def test_edge(self):
        self.write("config", json.dumps({"config": {"Labels": {"org.opencontainers.image.revision": "d" * 40}}}).encode())
        # The first one is a mistake
        output, error = self.publish(passwords=("secret-wrong", "secret-p384", "secret-p521"))
        self.assertIsNone(error, output)
        self.assertIn("This is not the password", output)
        self.assertIn(f"/compare/{'d' * 40}...{self.COMMIT}", output)
        self.assertIn("Published 2 images", output)
        for name, digest in self.digests.items():
            # The users only get it after the signatures. The tag "main" belongs to the workflow.
            self.assertEqual(self.uploads(name), ["digest", "signature", "signature", "edge", "signature", "signature"])
            self.assertEqual(len(self.signatures(name)), 2)
            tagged = self.registry.manifests[f"a/{name}:edge"]
            self.assertEqual("sha256:" + hashlib.sha256(tagged).hexdigest(), digest)
        log = (self.directory / "log").read_text()
        self.assertIn("--workflow images.yml --branch main --event push --status success", log)
        for option in ("--source-ref refs/heads/main", f"--source-digest {self.COMMIT}", "--deny-self-hosted-runners",
                       "--signer-workflow project-ocre/ocre-sdk/.github/workflows/images.yml", "--repo project-ocre/ocre-sdk"):
            self.assertEqual(log.count(option + " ") + log.count(option + "\n"), log.count("attestation verify") +
                             (2 if option.startswith("--repo") else 0), option)

    def test_again(self):
        """It has stopped after the signatures. It needs no key, and makes no other ones."""
        self.write("signed", "\n".join(self.digests.values()).encode())
        output, error = self.publish(passwords=())
        self.assertIsNone(error, output)
        self.assertEqual([self.tags("one"), self.signatures("one")], [["edge"], []])

    def test_release(self):
        self.make_images("1.2.3")
        for tags, expected in (
                ([], ["1.2.3", "1.2", "latest"]), (["1.2.2", "1.1.9", "0.10.0"], ["1.2.3", "1.2", "latest"]),
                (["1.2.10"], ["1.2.3"]), (["1.10.0", "1.2.2"], ["1.2.3", "1.2"]),
                (["2.0.0-candidate", "2.0", "main"], ["1.2.3", "1.2", "latest"])):
            with self.subTest(tags=tags):
                self.registry.requests.clear()
                self.write("signed", b"")
                self.write("tags", json.dumps({"Tags": tags}).encode())
                output, error = self.publish("1.2.3")
                self.assertIsNone(error, output)
                self.assertEqual(self.tags("one"), expected)
        log = (self.directory / "log").read_text()
        self.assertIn("--branch v1.2.3 ", log)
        self.assertIn("--source-ref refs/tags/v1.2.3 ", log)

    def test_version_never_changes(self):
        self.make_images("1.2.3")
        self.write("tags", b'{"Tags": ["1.2.3"]}')
        self.write("digest", b"sha256:other\n")
        self.assertIn(":1.2.3 is already there, with other content", self.publish("1.2.3", passwords=())[1])
        self.assertEqual(self.registry.requests, [])

    def test_refused(self):
        """Nothing is signed or published"""
        images = self.directory / "images"

        def write(name, data):
            return lambda: self.write(name, data)

        def rename():
            self.build("-t", "ghcr.io/other/one:edge", "-o", str(images / "one.tar"), self.wasm)
        for message, change in (
                ("one is not from refs/heads/main of project-ocre/ocre-sdk. Do not sign it", write("foreign", b"one.tar")),
                ("The workflow has not published the images of main", write("runs", b"[]")),
                ("one.tar has a wrong name: ghcr.io/other/one:edge", rename),
                ("There is no file", (self.directory / "ocre-images-p521.pem").unlink)):
            with self.subTest(message=message):
                old = {path: path.read_bytes() for path in self.directory.rglob("*") if path.is_file()}
                change()
                self.assertIn(message, self.publish(passwords=())[1])
                for path, data in old.items():
                    path.write_bytes(data)
        self.answer = ""
        self.assertEqual(self.publish(passwords=())[1], "Nothing has changed")
        self.answer = "y"
        shutil.copy(self.directory / "ocre-images-p521.pem", self.directory / "ocre-images-p384.pem")
        self.assertIn("is not the public key of", self.publish(passwords=("secret-p384",))[1])
        self.assertEqual(self.registry.requests, [])
        self.assertEqual(self.publish("1.2", passwords=())[1], "2")

    def test_published_in_the_meantime(self):
        """While it waits for the password, another terminal publishes a newer version, or a newer commit of main"""
        ask = self.program.ask_password
        newer = json.dumps({"config": {"Labels": {"org.opencontainers.image.revision": "e" * 40}}}).encode()
        for arguments, name, data in (((), "config", newer), (("1.2.3",), "tags", b'{"Tags": ["1.2.4"]}')):
            with self.subTest(arguments=arguments):
                self.make_images(*arguments or ("edge",))
                self.registry.requests.clear()
                self.write("signed", b"")

                def wait(*keys):
                    self.write(name, data)  # pylint: disable=cell-var-from-loop
                    return ask(*keys)
                with unittest.mock.patch.object(self.program, "ask_password", wait):
                    self.assertIn("Other images were published in the meantime", self.publish(*arguments)[1])
                self.assertEqual(self.uploads("one"), ["digest", "signature", "signature"])

    def test_login(self):
        """skopeo and ocre-image can use another login than the one of Docker"""
        logins = ("docker login -u USER ghcr.io", "skopeo login -u USER ghcr.io")
        (self.directory / "tags").unlink()
        error = self.publish(passwords=())[1]
        for text in ("does not say which tags", *logins):
            self.assertIn(text, error)
        self.assertEqual(self.registry.requests, [])
        self.write("tags", b'{"Tags": []}')
        self.registry.fail = {("PUT", "/manifests/"): (403, b"", {})}
        error = self.publish()[1]
        for text in ("is not published", *logins):
            self.assertIn(text, error)

    def test_signature_does_not_arrive(self):
        self.program.is_signed = lambda *_: False
        self.assertIn("Its tags have not changed", self.publish()[1])
        self.assertEqual(self.tags("one"), [])


class Container(unittest.TestCase):
    """The tests that need Docker"""

    def test_cleanup(self):
        """The container is removed also if something fails before the tests, but not with --keep"""
        with unittest.mock.patch.object(sys, "path", [str(TOOLS), *sys.path]):
            import oci_tools
            modules = [importlib.import_module(name) for name in ("test_compatibility", "test_samples")]
        for module in modules:
            for keep in (False, True):
                with self.subTest(module=module.__name__, keep=keep), \
                        unittest.mock.patch.object(module, "options", unittest.mock.Mock(keep=keep)), \
                        unittest.mock.patch.object(oci_tools.Tools, "install", side_effect=AssertionError("no network")), \
                        unittest.mock.patch.object(oci_tools, "docker", return_value=""), \
                        unittest.mock.patch.object(oci_tools.subprocess, "run") as run:
                    with self.assertRaisesRegex(AssertionError, "no network"):
                        module.setUpModule()
                    before = run.call_count
                    unittest.doModuleCleanups()
                    commands = [call.args[0] for call in run.call_args_list[before:]]
                    names = [command[-1] for command in commands if command[:2] == ["docker", "rm"]]
                    name = {"test_compatibility": oci_tools.NAME, "test_samples": "ocre-samples-test"}[module.__name__]
                    self.assertEqual(names, [] if keep else [name])


if __name__ == "__main__":
    unittest.main()
