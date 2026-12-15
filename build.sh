#!/bin/bash
# GemGL build wrapper.
#
#   ./build.sh             debug build in ./build, binary -> bin/GemGL
#   ./build.sh release     release build in ./build-release
#   ./build.sh linux       packageable linux build -> bin/linux
#   ./build.sh windows 64  MinGW-w64 cross build -> bin/windows/64
#   ./build.sh all         linux + windows 64
#
# Havel static libraries must exist first (see havel/ submodule):
#   cd havel && ./build.sh 6 build && cd ..
set -e
set -o pipefail

LOG_FILE="build.log"
BUILD_DIR="build"
BIN_DIR="bin"
PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"

log() { echo "$(date '+%Y-%m-%d %H:%M:%S') - $1" | tee -a "$LOG_FILE"; }

build_native() {
    local build_dir="$1" build_type="$2"
    cmake -S "$PROJECT_DIR" -B "$build_dir" -DCMAKE_BUILD_TYPE="$build_type"
    cmake --build "$build_dir" -j"$(nproc)"
}

mkdir -p "$BIN_DIR" "$BUILD_DIR/zip"

case "$1" in
    linux)
        log "Starting Linux build..."
        build_native "$BUILD_DIR/linux" Debug
        rm -rf "$BIN_DIR/linux/"*
        mkdir -p "$BIN_DIR/linux"
        rsync -a --exclude='*.o' --exclude='*.cmake' --exclude='CMakeFiles' \
              --exclude='Makefile' --exclude='*.d' --exclude='*.ts' \
              "$BUILD_DIR/linux/" "$BIN_DIR/linux/"
        log "Linux build completed -> $BIN_DIR/linux"
        ;;
    release)
        log "Starting release build..."
        build_native "$BUILD_DIR/../build-release" Release
        log "Release build completed"
        ;;
    windows)
        if [ "$#" -ne 2 ] || { [ "$2" != "32" ] && [ "$2" != "64" ]; }; then
            echo "usage: $0 windows {32|64}" >&2
            exit 1
        fi
        local arch="$2" toolchain src_toolchain
        if [ "$arch" = "64" ]; then
            src_toolchain="x86_64-w64-mingw32"
        else
            src_toolchain="i686-w64-mingw32"
        fi
        toolchain="${CROSS_TOOLCHAIN:-$src_toolchain}"
        log "Starting Windows $arch-bit build ($toolchain)..."
        cmake -S "$PROJECT_DIR" -B "$BUILD_DIR/windows_$arch" \
            -DCMAKE_SYSTEM_NAME=Windows \
            -DCMAKE_C_COMPILER="${toolchain}-gcc" \
            -DCMAKE_CXX_COMPILER="${toolchain}-g++" \
            -DCMAKE_FIND_ROOT_PATH="/usr/${toolchain}" \
            -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
            -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
            -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY
        cmake --build "$BUILD_DIR/windows_$arch" -j"$(nproc)"
        rm -rf "$BIN_DIR/windows/$arch/"*
        mkdir -p "$BIN_DIR/windows/$arch"
        rsync -a --exclude='*.o' --exclude='*.cmake' --exclude='CMakeFiles' \
              --exclude='Makefile' --exclude='*.d' --exclude='*.ts' \
              "$BUILD_DIR/windows_$arch/" "$BIN_DIR/windows/$arch/"
        log "Windows $arch-bit build completed -> $BIN_DIR/windows/$arch"
        ;;
    all)
        "$0" linux
        "$0" windows 64
        ;;
    ""|*)
        log "Starting default debug build..."
        build_native "$BUILD_DIR" Debug
        log "Build completed -> $BIN_DIR/GemGL"
        ;;
esac