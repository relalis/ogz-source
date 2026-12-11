#!/bin/bash
# Build on Linux.
#
#   ./build-linux.sh            # game client (SDL2 + Vulkan) -> build/linux-client/bin/Gunz
#   ./build-linux.sh server     # MatchServer, Locator, PatchCreator -> build/linux-server/bin/
#   ./build-linux.sh all        # both
# Extra arguments after the target are passed to cmake.
#
# Prerequisites (Debian/Ubuntu):
#   sudo apt install build-essential cmake ninja-build pkg-config libsdl2-dev libfreetype-dev libbullet-dev \
#        libopus-dev libportaudio2 portaudio19-dev libsodium-dev libcurl4-openssl-dev libssl-dev libsqlite3-dev \
#        zlib1g-dev libvulkan-dev vulkan-tools mesa-vulkan-drivers glslang-tools
# At run time the client needs a Vulkan driver (mesa-vulkan-drivers, or the NVIDIA/AMD proprietary one).
set -euo pipefail
cd "$(dirname "$0")"

WHAT="${1:-client}"
[ $# -gt 0 ] && shift

build_client() {
	cmake -S src -B build/linux-client -G Ninja -DCMAKE_BUILD_TYPE=Release -DGUNZ_BUILD_CLIENT=ON "$@"
	cmake --build build/linux-client
	echo; echo "Built: build/linux-client/bin/Gunz"
	echo "Run with:  ./run-linux.sh /path/to/gunz/client/data"
}
build_server() {
	cmake -S src -B build/linux-server -G Ninja -DCMAKE_BUILD_TYPE=Release -DGUNZ_BUILD_CLIENT=OFF -DGUNZ_BUILD_SERVER=ON "$@"
	cmake --build build/linux-server
	echo; echo "Built server binaries in build/linux-server/bin/"
}

case "$WHAT" in
	client) build_client "$@" ;;
	server) build_server "$@" ;;
	all)    build_client "$@"; build_server "$@" ;;
	*) echo "usage: $0 [client|server|all] [cmake args]"; exit 1 ;;
esac
