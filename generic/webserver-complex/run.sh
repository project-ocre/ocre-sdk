#!/bin/sh
# The image has to be in the directory "images" of the working directory of Ocre
ocre run --rm -D /dev/network=net webserver-complex.wasm
