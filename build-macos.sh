#!/bin/bash
# Build the Open GunZ client (Vulkan via MoltenVK + SDL2) on macOS.
#
#   ./build-macos.sh            # configure + build Release into build/macos
#
# Prerequisites (Homebrew):
#   brew install cmake ninja pkg-config sdl2 freetype bullet opus portaudio libsodium \
#                curl openssl@3 sqlite zlib molten-vk vulkan-loader vulkan-headers
set -euo pipefail

cd "$(dirname "$0")"
BREW="$(brew --prefix)"
BUILD=build/macos

export PKG_CONFIG_PATH="$BREW/lib/pkgconfig:$BREW/opt/openssl@3/lib/pkgconfig:$BREW/opt/curl/lib/pkgconfig:${PKG_CONFIG_PATH:-}"

cmake -S src -B "$BUILD" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DGUNZ_BUILD_CLIENT=ON \
	-DCMAKE_PREFIX_PATH="$BREW;$BREW/opt/openssl@3;$BREW/opt/curl" \
	-DOPENSSL_ROOT_DIR="$BREW/opt/openssl@3" \
	"$@"
cmake --build "$BUILD"

echo
echo "Built: $BUILD/bin/Gunz"
echo "Run with:  ./run-macos.sh /path/to/gunz/client/data"
