#!/usr/bin/env bash
# Install Trado (VST3, AU MIDI FX, and local Pazo integration) on macOS.
# Runs entirely in user space (no sudo required).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_HOME="${TRADO_INSTALL_HOME:-$HOME}"
UNINSTALL=0

usage() {
  cat <<'EOF'
Usage: bash ./install.sh [--uninstall] [--prefix-home <dir>]

Installs Trado.vst3, Trado MIDI.component, and the local Pazo integration
into your macOS user Library (no sudo required).
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --uninstall)
      UNINSTALL=1
      shift
      ;;
    --prefix-home)
      if [ "$#" -lt 2 ]; then
        echo "Error: --prefix-home requires a directory argument." >&2
        exit 1
      fi
      TARGET_HOME="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      usage >&2
      exit 1
      ;;
  esac
done

VST3_DIR="$TARGET_HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$TARGET_HOME/Library/Audio/Plug-Ins/Components"
BIN_DIR="$TARGET_HOME/Library/Application Support/Valongo Audio/bin"

if [ "$UNINSTALL" -eq 1 ]; then
  rm -rf "$VST3_DIR/Trado.vst3" "$AU_DIR/Trado MIDI.component"
  rm -f "$BIN_DIR/pazo-link" "$BIN_DIR/pazo-midi"
  echo "Removed Trado plug-ins and local Pazo helpers from $TARGET_HOME/Library."
  exit 0
fi

SRC_VST3="$SCRIPT_DIR/Trado.vst3"
SRC_AU="$SCRIPT_DIR/Trado MIDI.component"
SRC_LINK="$SCRIPT_DIR/bin/pazo-link"
SRC_MIDI="$SCRIPT_DIR/bin/pazo-midi"

for required in "$SRC_VST3" "$SRC_AU" "$SRC_LINK" "$SRC_MIDI"; do
  if [ ! -e "$required" ]; then
    echo "Error: missing expected release file: $required" >&2
    exit 1
  fi
done

# Clear macOS quarantine attribute on unsigned beta bundles and helpers.
if command -v xattr >/dev/null 2>&1; then
  xattr -cr "$SCRIPT_DIR" 2>/dev/null || true
fi

mkdir -p "$VST3_DIR" "$AU_DIR" "$BIN_DIR"

# Replace bundles cleanly so stale files from older versions never remain.
rm -rf "$VST3_DIR/Trado.vst3" "$AU_DIR/Trado MIDI.component"
ditto "$SRC_VST3" "$VST3_DIR/Trado.vst3"
ditto "$SRC_AU" "$AU_DIR/Trado MIDI.component"

# Install helper binaries via atomic rename: overwriting a signed/ad-hoc binary in place makes macOS kill it.
install_helper() {
  local src="$1"
  local name="$2"
  local tmp="$BIN_DIR/$name.new.$$"
  cp "$src" "$tmp"
  chmod 0755 "$tmp"
  mv -f "$tmp" "$BIN_DIR/$name"
}

install_helper "$SRC_LINK" "pazo-link"
install_helper "$SRC_MIDI" "pazo-midi"

if command -v xattr >/dev/null 2>&1; then
  xattr -cr "$VST3_DIR/Trado.vst3" "$AU_DIR/Trado MIDI.component" \
    "$BIN_DIR/pazo-link" "$BIN_DIR/pazo-midi" 2>/dev/null || true
fi

cat <<EOF
Trado installed successfully:
  - VST3:       $VST3_DIR/Trado.vst3
  - AU MIDI FX: $AU_DIR/Trado MIDI.component
  - Pazo bridge installed in $BIN_DIR

Next steps:
  1. Restart your DAW (if Logic Pro does not show Trado MIDI under MIDI FX,
     restart Logic or log out of macOS and back in).
  2. To pair Trado with Pazo, run: pazo setup --profile trado
EOF
