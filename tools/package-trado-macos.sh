#!/usr/bin/env bash
# Assemble Trado-macOS-beta1.zip (plug-ins + Pazo helpers + install.sh) from a CMake build dir.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-build-universal}"
BUILD_TYPE="${2:-Release}"
OUT_DIR="${3:-dist}"
REQUIRE_UNIVERSAL=0

shift $(( $# >= 3 ? 3 : $# )) || true
while [ "$#" -gt 0 ]; do
  case "$1" in
    --require-universal)
      REQUIRE_UNIVERSAL=1
      shift
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

case "$BUILD_DIR" in
  /*) ;;
  *) BUILD_DIR="$REPO_ROOT/$BUILD_DIR" ;;
esac

case "$OUT_DIR" in
  /*) ;;
  *) OUT_DIR="$REPO_ROOT/$OUT_DIR" ;;
esac

VST3_SRC="$BUILD_DIR/Trado_artefacts/$BUILD_TYPE/VST3/Trado.vst3"
AU_SRC="$BUILD_DIR/TradoMIDI_artefacts/$BUILD_TYPE/AU/Trado MIDI.component"
LINK_SRC="$BUILD_DIR/pazo-link"
MIDI_SRC="$BUILD_DIR/pazo-midi"
INSTALLER_SRC="$REPO_ROOT/tools/install-trado-macos.sh"

for required in "$VST3_SRC" "$AU_SRC" "$LINK_SRC" "$MIDI_SRC" "$INSTALLER_SRC"; do
  if [ ! -e "$required" ]; then
    echo "Error: missing build artefact: $required" >&2
    exit 1
  fi
done

if [ "$REQUIRE_UNIVERSAL" -eq 1 ]; then
  for bin in \
    "$VST3_SRC/Contents/MacOS/Trado" \
    "$AU_SRC/Contents/MacOS/Trado MIDI" \
    "$LINK_SRC" \
    "$MIDI_SRC"; do
    lipo "$bin" -verify_arch x86_64 arm64 || {
      echo "Error: binary is not universal (x86_64 + arm64): $bin" >&2
      exit 1
    }
  done
fi

PACKAGE_NAME="${TRADO_PACKAGE_NAME:-Trado-macOS-beta1}"
STAGE_ROOT="$OUT_DIR/$PACKAGE_NAME"
ZIP_PATH="$OUT_DIR/$PACKAGE_NAME.zip"
SHA_PATH="$ZIP_PATH.sha256"

rm -rf "$STAGE_ROOT" "$ZIP_PATH" "$SHA_PATH"
mkdir -p "$STAGE_ROOT/bin"

ditto "$VST3_SRC" "$STAGE_ROOT/Trado.vst3"
ditto "$AU_SRC" "$STAGE_ROOT/Trado MIDI.component"

# JUCE can generate moduleinfo.json after signing the VST3. Seal the
# finished bundles for the beta and retain any valid existing signature.
for bundle in "$STAGE_ROOT/Trado.vst3" "$STAGE_ROOT/Trado MIDI.component"; do
  if ! codesign --verify --strict "$bundle" 2>/dev/null; then
    codesign --force --sign - "$bundle"
  fi
  codesign --verify --strict "$bundle"
done

cp "$LINK_SRC" "$STAGE_ROOT/bin/pazo-link"
cp "$MIDI_SRC" "$STAGE_ROOT/bin/pazo-midi"
chmod 0755 "$STAGE_ROOT/bin/pazo-link" "$STAGE_ROOT/bin/pazo-midi"

cp "$INSTALLER_SRC" "$STAGE_ROOT/install.sh"
chmod 0755 "$STAGE_ROOT/install.sh"

cp "$REPO_ROOT/LICENSE" "$STAGE_ROOT/LICENSE"
cp "$REPO_ROOT/NOTICE.md" "$STAGE_ROOT/NOTICE.md"
cp "$REPO_ROOT/TRADEMARK.md" "$STAGE_ROOT/TRADEMARK.md"
cp "$REPO_ROOT/docs/QUICKSTART-TRADO.md" "$STAGE_ROOT/QUICKSTART-TRADO.md"

# Package regular bundle files without local filesystem metadata.
ditto -c -k --norsrc --keepParent "$STAGE_ROOT" "$ZIP_PATH"
(cd "$OUT_DIR" && shasum -a 256 "$(basename "$ZIP_PATH")" > "$(basename "$SHA_PATH")")

echo "Packaged: $ZIP_PATH"
cat "$SHA_PATH"
