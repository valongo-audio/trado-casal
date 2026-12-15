#!/usr/bin/env bash
# Expand a Trado & Casal macOS .pkg and check its layout: the five component packages, Universal
# binaries, valid code signatures, non-relocatable plug-in bundles, the required helpers choice,
# Casal's Vital presets, docs and uninstaller.
#
# Usage: bash tools/verify-macos-pkg.sh <path/to/package.pkg> [scratch-dir]
set -euo pipefail

PKG_PATH="${1:?usage: verify-macos-pkg.sh <package.pkg> [scratch-dir]}"
CHECK_DIR="${2:-$(mktemp -d "${TMPDIR:-/tmp}/valongo-pkg-check.XXXXXX")/expanded}"

rm -rf "$CHECK_DIR"
pkgutil --expand-full "$PKG_PATH" "$CHECK_DIR"

dist="$CHECK_DIR/Distribution"
grep -q 'hostArchitectures="x86_64,arm64"' "$dist"
grep -q 'os-version min="10.15"' "$dist"
# The helpers choice must stay required: pazo-link and pazo-midi always match the plug-ins.
python3 - "$dist" <<'EOF'
import sys
import xml.etree.ElementTree as ET
root = ET.parse(sys.argv[1]).getroot()
choices = {c.get("id"): c for c in root.iter("choice")}
expected = {"choice_vst3", "choice_au", "choice_casal_vst3", "choice_casal_au", "choice_helpers"}
missing = expected - choices.keys()
if missing:
    raise SystemExit(f"Distribution is missing choices: {sorted(missing)}")
helpers = choices["choice_helpers"]
if helpers.get("enabled") != "false" or helpers.get("selected") != "true":
    raise SystemExit("choice_helpers must be selected=\"true\" enabled=\"false\" (required)")
EOF

for component in trado-vst3 trado-au casal-vst3 casal-au; do
  ! grep -q '<relocate>' "$CHECK_DIR/$component.pkg/PackageInfo"
done

trado_vst3="$CHECK_DIR/trado-vst3.pkg/Payload/Library/Audio/Plug-Ins/VST3/Trado.vst3"
trado_au="$CHECK_DIR/trado-au.pkg/Payload/Library/Audio/Plug-Ins/Components/Trado MIDI.component"
casal_vst3="$CHECK_DIR/casal-vst3.pkg/Payload/Library/Audio/Plug-Ins/VST3/Casal.vst3"
casal_au="$CHECK_DIR/casal-au.pkg/Payload/Library/Audio/Plug-Ins/Components/Casal MIDI.component"
support="$CHECK_DIR/pazo-helpers.pkg/Payload/Library/Application Support/Valongo Audio"

for bundle in "$trado_vst3" "$trado_au" "$casal_vst3" "$casal_au"; do
  codesign --verify --strict "$bundle"
done
for helper in "$support/bin/pazo-link" "$support/bin/pazo-midi"; do
  test -x "$helper"
  codesign --verify --strict "$helper"
done

lipo "$trado_vst3/Contents/MacOS/Trado" -verify_arch x86_64 arm64
lipo "$trado_au/Contents/MacOS/Trado MIDI" -verify_arch x86_64 arm64
lipo "$casal_vst3/Contents/MacOS/Casal" -verify_arch x86_64 arm64
lipo "$casal_au/Contents/MacOS/Casal MIDI" -verify_arch x86_64 arm64
lipo "$support/bin/pazo-link" -verify_arch x86_64 arm64
lipo "$support/bin/pazo-midi" -verify_arch x86_64 arm64

test -x "$support/uninstall.sh"
test -f "$support/Docs/LICENSE"
test -f "$support/Docs/TRADEMARK.md"
test -f "$support/Docs/QUICKSTART-TRADO.md"
preset_count="$(find "$support/Casal/Presets/Vital" -name '*.vital' -type f | wc -l | tr -d ' ')"
if [ "$preset_count" -lt 1 ]; then
  echo "Error: no Casal Vital presets in the helpers package" >&2
  exit 1
fi
test -x "$CHECK_DIR/trado-au.pkg/Scripts/postinstall"
test -x "$CHECK_DIR/casal-au.pkg/Scripts/postinstall"

echo "Package layout OK: $PKG_PATH ($preset_count Casal Vital presets)"
