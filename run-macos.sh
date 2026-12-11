#!/bin/bash
# Launch the client. The first argument is the directory holding the game data
# (system/, Model/, Maps/, Sound/, ...); the remaining arguments go to the game.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DATA="${1:?usage: run-macos.sh <game-data-dir> [game args]}"
shift
# --direct: also offer the "Debug Server" entry, which connects to the IP/port typed into the login window
# (default from <SERVER> in ~/Documents/Open GunZ/config.xml). Needed when you run a MatchServer without a locator.
if [ "${1:-}" = "--direct" ]; then export GUNZ_DIRECT_CONNECT=1; shift; fi
BREW="$(brew --prefix 2>/dev/null || echo /opt/homebrew)"

# Let the Vulkan loader find MoltenVK even if the Homebrew search paths are not compiled in.
if [ -z "${VK_ICD_FILENAMES:-}" ]; then
	for f in "$BREW/etc/vulkan/icd.d/MoltenVK_icd.json" "$BREW/share/vulkan/icd.d/MoltenVK_icd.json" \
	         "/usr/local/etc/vulkan/icd.d/MoltenVK_icd.json"; do
		[ -f "$f" ] && export VK_ICD_FILENAMES="$f" && break
	done
fi
export DYLD_FALLBACK_LIBRARY_PATH="$BREW/lib:${DYLD_FALLBACK_LIBRARY_PATH:-}"
export GUNZ_DATA_DIR="$DATA"
exec "$HERE/build/macos/bin/Gunz" "$@"
