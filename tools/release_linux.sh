#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make Synthia-VERSION-Linux.tar.gz: one folder that runs on most Linux systems, to put on GitHub.
#
#   tools/release_linux.sh
#
# It needs podman, and nothing else. A program runs on systems as old as the one it was built on, but not on older
# ones. So it is built in a container with Ubuntu 22.04. That also works on Guix, whose own programs run only there.
set -eu

IMAGE="docker.io/library/ubuntu:22.04"
# The version is fixed, with its SHA-256, so that a build today and one next year are the same.
SDL="SDL2-2.32.10"
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz"
SDL_SHA="5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"

if [ "${1:-}" != --inside ]; then
  root=$(cd "$(dirname "$0")/.." && pwd)
  command -v podman >/dev/null || { echo "This needs podman." >&2; exit 1; }
  echo "Building in a container. This takes some minutes, and downloads about 300 MB."
  exec podman run --rm --volume "$root:/synthia" "$IMAGE" sh /synthia/tools/release_linux.sh --inside
fi

# From here on we are in the container, where everything but /synthia is thrown away at the end.
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
# The libraries after g++ are for SDL2. It looks for them when it starts, and does without the ones that aren't there.
apt-get install -y -qq --no-install-recommends ca-certificates cmake curl g++ make pkg-config \
  libasound2-dev libdbus-1-dev libgl-dev libegl-dev libjack-jackd2-dev libpipewire-0.3-dev libpulse-dev libudev-dev \
  libwayland-dev libx11-dev libxcursor-dev libxext-dev libxfixes-dev libxi-dev libxkbcommon-dev libxrandr-dev \
  libxss-dev wayland-protocols >/dev/null

mkdir -p /build
cd /build
curl -fsSL --retry 3 -o sdl.tar.gz "$SDL_URL"
echo "$SDL_SHA  sdl.tar.gz" | sha256sum --check --quiet
tar -xzf sdl.tar.gz
cmake -S "$SDL" -B sdl -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF \
  -DCMAKE_INSTALL_PREFIX=/build/sdl-ready >sdl.log || { cat sdl.log; exit 1; }
cmake --build sdl -j "$(nproc)"
cmake --install sdl >/dev/null

# libGL.so.1 is on every desktop. The newer library that CMake would take isn't.
cmake -S /synthia -B synthia -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/build/sdl-ready \
  -DOpenGL_GL_PREFERENCE=LEGACY -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -s"
cmake --build synthia -j "$(nproc)"
synthia/synth_tests

version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' synthia/CMakeCache.txt)
cmake --install synthia --component linux --prefix /build/Synthia-Linux >/dev/null
tar -czf "/synthia/Synthia-$version-Linux.tar.gz" --owner=0 --group=0 Synthia-Linux
echo "Done. The file is Synthia-$version-Linux.tar.gz"
