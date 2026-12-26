#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Get the newest Synthia, build it when something has changed, and start it. Double-click it, or run it in Terminal.
#
#   ./start_macos.command                 update, build if needed, start
#   ./start_macos.command --rebuild       build again from nothing, then start
#   ./start_macos.command --no-start      update and build only
#   ./start_macos.command --preset NAME   other arguments go to Synthia
#
# The finished program is Synthia.app beside this file. It needs nothing else: drag it into Applications, or copy it
# to another Mac of the same kind (Intel or Apple). CMake and SDL2 go into the folder .mac beside this file, and
# nothing is installed, except for Apple's own compiler if there is none.
#
# This file also works alone, without the rest of the source. Then it gets the source first.
# The bash of macOS is from 2007, so nothing newer than version 3.2 may be used here.

REPO="https://github.com/mauriciosantoshoyos-hub/synthia.git"

# Versions are fixed, with the SHA-256 of each file, so that a build today and one next year are the same.
CMAKE_NAME="cmake-4.4.3"
CMAKE_URL="https://github.com/Kitware/CMake/releases/download/v4.4.3/cmake-4.4.3-macos-universal.tar.gz"
CMAKE_SHA="0c5d65251c14cc884bfa16bdbed3c263ce5bffe2e21c0d0d00962cb0610464fa"
SDL_NAME="SDL2-2.32.10"
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.dmg"
SDL_SHA="4a7ac31640d70214e848f994be8a12849c0f97918a7e6c2e27a40036166d1a7f"

HERE="$(cd "$(dirname "$0")" && pwd)" || exit 1
WORK="$HERE/.mac"
BUILD="$WORK/build"
APP="$HERE/Synthia.app"

fail() {
  echo
  echo "$1"
  exit 1
}

# Apple's compiler, which comes with git.
check_compiler() {
  local version
  version="$(sw_vers -productVersion)"
  [ "${version%%.*}" -ge 11 ] || fail "This needs macOS 11 or newer. This Mac has $version."
  if ! xcode-select -p >/dev/null 2>&1; then
    xcode-select --install >/dev/null 2>&1
    fail "Synthia needs Apple's compiler. Choose Install in the window that opens now. When that is done, start this again."
  fi
  # For example when Xcode was updated, and nobody has agreed to its license since.
  local problem
  problem="$(/usr/bin/clang++ --version 2>&1)" || fail "Apple's compiler doesn't work yet. It says:
$problem"
}

# Download a file into .mac and make sure it is the right one.
#   $1 address   $2 SHA-256   $3 what to call it   $4 where to put it
download() {
  echo "Downloading $3."
  if ! curl -fL --retry 3 --progress-bar -o "$4" "$1"; then
    rm -f "$4"
    echo "The download failed. Are you online?"
    return 1
  fi
  if [ "$(shasum -a 256 "$4" | cut -d ' ' -f 1)" != "$2" ]; then
    rm -f "$4"
    echo "The downloaded file isn't the expected one, so it won't be used. Try again later."
    return 1
  fi
}

# Each tool gets its name only when it is complete, so half a folder is never taken for a whole one.
get_cmake() {
  [ -d "$WORK/$CMAKE_NAME" ] && return 0
  download "$CMAKE_URL" "$CMAKE_SHA" "CMake, 90 MB. This happens only once" "$WORK/download.tar.gz" || return 1
  rm -rf "$WORK/new"
  mkdir "$WORK/new" && tar -xzf "$WORK/download.tar.gz" -C "$WORK/new" --strip-components 1 && mv "$WORK/new" "$WORK/$CMAKE_NAME" || return 1
  rm -f "$WORK/download.tar.gz"
}

get_sdl() {
  [ -d "$WORK/$SDL_NAME" ] && return 0
  download "$SDL_URL" "$SDL_SHA" "SDL2, 2 MB" "$WORK/download.dmg" || return 1
  rm -rf "$WORK/new"
  mkdir -p "$WORK/new" "$WORK/disk" || return 1
  hdiutil attach "$WORK/download.dmg" -nobrowse -readonly -quiet -mountpoint "$WORK/disk" </dev/null || return 1
  cp -R "$WORK/disk/SDL2.framework" "$WORK/new/"
  local copied=$?
  hdiutil detach "$WORK/disk" -quiet || hdiutil detach "$WORK/disk" -force -quiet
  [ $copied -eq 0 ] && mv "$WORK/new" "$WORK/$SDL_NAME" || return 1
  rm -f "$WORK/download.dmg"
}

configure() {
  "$CMAKE" -G "Unix Makefiles" -S "$HERE" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DSDL2_DIR="$WORK/$SDL_NAME/SDL2.framework/Resources/CMake"
}

build() {
  mkdir -p "$WORK" && get_cmake && get_sdl || return 1
  CMAKE="$WORK/$CMAKE_NAME/CMake.app/Contents/bin/cmake"
  [ -n "$1" ] && rm -rf "$BUILD"
  echo "Building Synthia. The first time takes some minutes, later only what has changed is built."
  # It fails when the folder was moved. A fresh start helps.
  configure || { rm -rf "$BUILD"; configure; } || return 1
  "$CMAKE" --build "$BUILD" --target synth -j "$(sysctl -n hw.ncpu)" || return 1
}

# Put the app together in .mac, and let it take the old one's place only when it is complete.
package() {
  if ps -axww -o comm= | grep -qxF "$APP/Contents/MacOS/Synthia"; then
    fail "Synthia is still open. Close it, then start this again to get the new version."
  fi
  rm -rf "$WORK/app"
  if ! "$CMAKE" --install "$BUILD" --component macos --strip --prefix "$WORK/app" >"$WORK/install.log" 2>&1; then
    cat "$WORK/install.log"
    fail "The app couldn't be put together."
  fi
  rm -rf "$APP" && mv "$WORK/app/Synthia.app" "$APP" || fail "The new version couldn't be put into $HERE."
  echo "Done. The program is $APP"
}

start_app() {
  if [ $# -gt 0 ]; then open "$APP" --args "$@"; else open "$APP"; fi
}

main() {
  [ "$(uname -s)" = Darwin ] || fail "This is for macOS. On Guix use start_guix.scm, on Windows start_win.bat."
  if [ "$1" = --updated ]; then
    shift
  else
    check_compiler
    if [ ! -f "$HERE/CMakeLists.txt" ]; then
      if [ ! -f "$HERE/synthia/start_macos.command" ]; then
        echo "Getting Synthia."
        git clone "$REPO" "$HERE/synthia" || fail "Synthia couldn't be downloaded. Are you online?"
      fi
      exec /bin/bash "$HERE/synthia/start_macos.command" "$@"
    fi
    echo "Looking for updates..."
    git -C "$HERE" pull --ff-only || echo "No update this time: you are offline, or files here were changed. Going on with what is here."
    # The update may have changed this file too, so the new one does the rest.
    exec /bin/bash "$HERE/start_macos.command" --updated "$@"
  fi

  local rebuild="" start=1
  local arguments=()
  while [ $# -gt 0 ]; do
    case "$1" in
      --rebuild) rebuild=1 ;;
      --no-start) start="" ;;
      *) arguments+=("$1") ;;
    esac
    shift
  done

  if build "$rebuild"; then
    package
  else
    echo
    echo "Synthia couldn't be built. The reason is above."
    [ -d "$APP" ] && [ -n "$start" ] || exit 1
    read -r -p "The last version that worked is still there. Press Return to start it. "
  fi
  if [ -n "$start" ]; then start_app "${arguments[@]}"; fi
}

# In one line, so that bash has read everything before an update changes this file.
main "$@"; exit
