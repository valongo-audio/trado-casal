#!/usr/bin/env bash
# Clean install of a local Trado/Casal/Reza/Pazo .pkg, for testing on the developer's Mac.
#   bash tools/clean-install-macos.sh [--dry-run] [path/to/installer.pkg]
# Without a path it takes the newest .pkg in dist/. Run it as your normal user; it asks for sudo itself.
#
# 1. Runs tools/macos-pkg/uninstall-macos.sh (system plug-ins, shared files, receipts, Pazo CLI and MCP setup).
# 2. Moves per-user plug-in copies (left by `make build`) out of the plug-in folders, so no DAW loads them instead.
# 3. Drops the Audio Unit cache and Pazo's uv cache.
# 4. Installs the package and checks that what is on disk is what the package carries.
# User songs, styles, kits, presets and settings are never touched.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="$HOME/.local/bin:/opt/homebrew/bin:/usr/local/bin:$PATH"

DRY_RUN=0
PKG=""
for arg in "$@"; do
  case "$arg" in
    --dry-run) DRY_RUN=1 ;;
    -h|--help) sed -n '2,11p' "${BASH_SOURCE[0]}"; exit 0 ;;
    -*) echo "Unknown option: $arg" >&2; exit 1 ;;
    *) PKG="$arg" ;;
  esac
done

fail() { echo "Error: $*" >&2; exit 1; }
run() { if [ "$DRY_RUN" -eq 1 ]; then printf 'would run:'; printf ' %q' "$@"; printf '\n'; else "$@"; fi; }

[ "$(id -u)" -ne 0 ] || fail "run it without sudo"
if [ -z "$PKG" ]; then
  PKG="$(ls -t "$REPO_ROOT"/dist/*.pkg 2>/dev/null | head -n 1 || true)"
fi
[ -n "$PKG" ] && [ -f "$PKG" ] || fail "no .pkg found (build one, or pass its path)"

# Everything that can reject the package happens before anything is removed.
echo "Package: $PKG"
if [ -f "$PKG.sha256" ]; then
  [ "$(awk '{print $1}' "$PKG.sha256")" = "$(shasum -a 256 "$PKG" | awk '{print $1}')" ] || fail "checksum does not match $PKG.sha256"
fi
TMP="$(mktemp -d "${TMPDIR:-/tmp}/valongo-clean-install.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
pkgutil --expand-full "$PKG" "$TMP/pkg" || fail "cannot read the package"
pkgutil --check-signature "$PKG" >/dev/null || echo "Warning: the package is not signed."

# A running DAW keeps the old plug-in loaded. This script never closes it for you.
RUNNING="$(ps -axo comm= | grep -E '/(Logic Pro[^/]*|REAPER|Bitwig Studio|Cubase[^/]*|Studio (One|Pro)[^/]*|Ableton Live[^/]*|Live|LUNA|MorningDAW)$' | sed 's|.*/||' | sort -u || true)"
if [ -n "$RUNNING" ]; then
  [ "$DRY_RUN" -eq 1 ] || fail "close your DAW first: $RUNNING"
  echo "Open DAW (a real run would stop here): $RUNNING"
fi

PLUGINS=(
  "VST3/Trado.vst3"
  "VST3/Casal.vst3"
  "VST3/Reza.vst3"
  "Components/Trado MIDI.component"
  "Components/Casal MIDI.component"
  "Components/Reza.component"
)

echo "== Uninstalling"
run sudo bash "$REPO_ROOT/tools/macos-pkg/uninstall-macos.sh"

echo "== Moving per-user plug-in copies aside"
BACKUP="$HOME/Library/Application Support/Valongo Audio/plugin-backup/$(date +%Y%m%d-%H%M%S)"
for plugin in "${PLUGINS[@]}"; do
  src="$HOME/Library/Audio/Plug-Ins/$plugin"
  [ -e "$src" ] || [ -L "$src" ] || continue
  run mkdir -p "$BACKUP/$(dirname "$plugin")"
  run mv "$src" "$BACKUP/$plugin"
done

echo "== Clearing caches"
run rm -rf "$HOME/Library/Caches/AudioUnitCache"
run rm -f "$HOME/Library/Preferences/com.apple.audio.InfoHelper.plist"
if command -v uv >/dev/null 2>&1; then
  run uv cache clean pazo
fi

echo "== Installing"
run sudo installer -pkg "$PKG" -target /
run killall -9 AudioComponentRegistrar 2>/dev/null || true

if [ "$DRY_RUN" -eq 1 ]; then
  echo "Dry run: nothing was changed."
  exit 0
fi

echo "== Checking"
BAD=0
for plugin in "${PLUGINS[@]}"; do
  payload="$(find "$TMP/pkg" -type d -path "*/Payload/Library/Audio/Plug-Ins/$plugin" | head -n 1)"
  [ -n "$payload" ] || continue
  if diff -rq "$payload" "/Library/Audio/Plug-Ins/$plugin" >/dev/null 2>&1; then
    echo "ok       $plugin"
  else
    echo "MISMATCH $plugin"
    BAD=1
  fi
done

# The Pazo step of the installer never fails it (offline, for example), so look at the result.
wheel="$(find "$TMP/pkg" -name 'pazo-*.whl' | head -n 1)"
if [ -n "$wheel" ]; then
  want="$(basename "$wheel" | cut -d- -f2)"
  have="$(uv tool list 2>/dev/null | awk '$1 == "pazo" { sub(/^v/, "", $2); print $2 }')"
  if [ "$have" = "$want" ]; then
    echo "ok       Pazo $have"
  else
    echo "MISMATCH Pazo: expected $want, found ${have:-nothing}. See ~/Library/Logs/Valongo Audio/pazo-install.log"
    BAD=1
  fi
fi

[ "$BAD" -eq 0 ] || fail "the installation does not match the package"
echo "Clean install done. Open your DAW and let it rescan the plug-ins."
