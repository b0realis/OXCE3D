#!/bin/sh
# Build both slices of the game and its native SDL3 runtime in one project.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
B="$ROOT/build-macos"
FLAGS="-ffile-prefix-map=$ROOT/="
cmake -S "$ROOT" -B "$B" \
	-DCMAKE_BUILD_TYPE=Release -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF -DCREATE_BUNDLE=OFF \
	-DCMAKE_POLICY_DEFAULT_CMP0069=NEW -DCMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE=ON \
	"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
	-DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" > /dev/null
echo "configured $B for the macOS app (cmake --build there)"
