#!/bin/sh
# Kept for existing release jobs. NativeSDL.cmake fetches, verifies and builds
# SDL3 and its add-ons with the game. Fail early if the build tools are missing.
set -eu
for tool in cc c++ cmake make pkg-config readelf objdump strip; do
	command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
