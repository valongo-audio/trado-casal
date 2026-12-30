#!/usr/bin/env bash
# Expand a Trado, Casal & Pazo macOS .pkg and check its layout: the six component packages,
# Universal binaries, valid code signatures, non-relocatable plug-in bundles, the required helpers
# choice, the optional Pazo choice (with no bundled Mach-O binaries), Casal's Vital presets, docs
# and uninstaller. If the package has Reza, it also checks its two ticked choices and the hidden content choice, the
# shared content package (factory kits and voices, licenses) and its postinstall; if it has not, that
# nothing of Reza is in it.
#
# Usage: bash tools/verify-macos-pkg.sh <path/to/package.pkg> [scratch-dir]
#        VERIFY_THIN=1 bash tools/verify-macos-pkg.sh ...   (local test package without arm64: skips only the Universal check)
set -euo pipefail

PKG_PATH="${1:?usage: verify-macos-pkg.sh <package.pkg> [scratch-dir]}"
CHECK_DIR="${2:-$(mktemp -d "${TMPDIR:-/tmp}/valongo-pkg-check.XXXXXX")/expanded}"

# Every binary must be Universal. VERIFY_THIN=1 (local test packages built on one architecture only) accepts either slice; never use it for a release.
universal() {
  if [ "${VERIFY_THIN:-0}" = "1" ]; then
    lipo "$1" -verify_arch x86_64 || lipo "$1" -verify_arch arm64
  else
    lipo "$1" -verify_arch x86_64 arm64
  fi
}

rm -rf "$CHECK_DIR"
pkgutil --expand-full "$PKG_PATH" "$CHECK_DIR"

dist="$CHECK_DIR/Distribution"
grep -q 'hostArchitectures="x86_64,arm64"' "$dist"
grep -q 'os-version min="10.15"' "$dist"
for art in welcome.rtfd conclusion.rtfd background.png background-dark.png; do
  test -s "$CHECK_DIR/Resources/$art"
done
# The helpers choice must stay required: pazo-link and pazo-midi always match the plug-ins.
python3 - "$dist" <<'EOF'
import sys
import xml.etree.ElementTree as ET
root = ET.parse(sys.argv[1]).getroot()
choices = {c.get("id"): c for c in root.iter("choice")}
expected = {"choice_vst3", "choice_au", "choice_casal_vst3", "choice_casal_au", "choice_helpers", "choice_pazo"}
reza = {"choice_reza_vst3", "choice_reza_au"}
missing = expected - choices.keys()
if missing:
    raise SystemExit(f"Distribution is missing choices: {sorted(missing)}")
present = reza & choices.keys()
if present and present != reza:
    raise SystemExit(f"Distribution has only one of the two Reza choices: {sorted(present)}")
for cid in present:
    c = choices[cid]
    if c.get("selected") != "true" or c.get("enabled") == "false":
        raise SystemExit(f"{cid} must be selected=\"true\" and optional (not disabled), like Trado and Casal")
    refs = [r.get("id") for r in c.iter("pkg-ref")]
    if len(refs) != 1:
        raise SystemExit(f"{cid} must hold only its own plug-in package (no package shared between visible choices): {refs}")
if present:
    own = {cid: choices[cid].find("pkg-ref").get("id") for cid in present}
    if own != {"choice_reza_vst3": "com.valongoaudio.reza.vst3.pkg", "choice_reza_au": "com.valongoaudio.reza.au.pkg"}:
        raise SystemExit(f"Reza plug-in choices point at the wrong packages: {own}")
    content = choices.get("choice_reza_content")
    if content is None:
        raise SystemExit("Distribution has Reza but no choice_reza_content")
    if content.get("visible") != "false":
        raise SystemExit("choice_reza_content must be visible=\"false\"")
    expr = content.get("selected") or ""
    if "choice_reza_vst3" not in expr or "choice_reza_au" not in expr or "||" not in expr:
        raise SystemExit("choice_reza_content must follow the two Reza choices (selected if either is)")
    if [r.get("id") for r in content.iter("pkg-ref")] != ["com.valongoaudio.reza.content.pkg"]:
        raise SystemExit("choice_reza_content must install only com.valongoaudio.reza.content.pkg")
elif "choice_reza_content" in choices:
    raise SystemExit("choice_reza_content is in a Distribution without the Reza plug-ins")
extra = set(choices) - expected - reza - {"choice_reza_content"}
if extra:
    raise SystemExit(f"Distribution has unexpected choices: {sorted(extra)}")
helpers = choices["choice_helpers"]
if helpers.get("enabled") != "false" or helpers.get("selected") != "true":
    raise SystemExit("choice_helpers must be selected=\"true\" enabled=\"false\" (required)")
pazo = choices["choice_pazo"]
if pazo.get("selected") != "true" or pazo.get("enabled") == "false":
    raise SystemExit("choice_pazo must be selected=\"true\" and optional (not disabled)")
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

universal "$trado_vst3/Contents/MacOS/Trado"
universal "$trado_au/Contents/MacOS/Trado MIDI"
universal "$casal_vst3/Contents/MacOS/Casal"
universal "$casal_au/Contents/MacOS/Casal MIDI"
universal "$support/bin/pazo-link"
universal "$support/bin/pazo-midi"

test -x "$support/uninstall.sh"
test -f "$support/Docs/LICENSE"
test -f "$support/Docs/TRADEMARK.md"
test -f "$support/Docs/QUICKSTART-TRADO.md"
# Preset installation belongs to the required helpers package, independent of Pazo.
test -x "$CHECK_DIR/pazo-helpers.pkg/Scripts/postinstall"
cmp -s "$CHECK_DIR/pazo-helpers.pkg/Scripts/postinstall" "$(dirname "${BASH_SOURCE[0]}")/macos-pkg/helpers-scripts/postinstall"
for preset in \
  "Vital/Bass/Horizon Warm Bass.vital" \
  "Vital/Melody/Horizon Satin Lead.vital" \
  "Surge XT/Chords/Horizon Warm Chords.fxp" \
  "Surge XT/Arp/Horizon Velvet Pluck.fxp"; do
  test -s "$support/Casal/Presets/$preset"
done
preset_count="$(find "$support/Casal/Presets/Vital" -name '*.vital' -type f | wc -l | tr -d ' ')"
if [ "$preset_count" -lt 1 ]; then
  echo "Error: no Casal Vital presets in the helpers package" >&2
  exit 1
fi
surge_count="$(find "$support/Casal/Presets/Surge XT" -name '*.fxp' -type f | wc -l | tr -d ' ')"
if [ "$surge_count" -lt 1 ]; then
  echo "Error: no Casal Surge XT presets in the helpers package" >&2
  exit 1
fi
# The factory styles on disk are the ones the plug-ins embed: every JSON of the source folders, no more.
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
for pair in "Trado:styles" "Casal:casal/data/styles"; do
  product="${pair%%:*}"
  source_dir="$repo_root/${pair#*:}"
  if ! diff -r -x README.md "$source_dir" "$support/$product/Styles" >/dev/null; then
    echo "Error: the $product factory styles in the helpers package differ from $source_dir" >&2
    exit 1
  fi
done
test -x "$CHECK_DIR/pazo-helpers.pkg/Scripts/preinstall"

# Reza: present in full or not at all.
if [ -d "$CHECK_DIR/reza-vst3.pkg" ]; then
  reza_vst3="$CHECK_DIR/reza-vst3.pkg/Payload/Library/Audio/Plug-Ins/VST3/Reza.vst3"
  reza_au="$CHECK_DIR/reza-au.pkg/Payload/Library/Audio/Plug-Ins/Components/Reza.component"
  reza_support="$CHECK_DIR/reza-content.pkg/Payload/Library/Application Support/Valongo Audio"
  for component in reza-vst3 reza-au; do
    ! grep -q '<relocate>' "$CHECK_DIR/$component.pkg/PackageInfo"
  done
  codesign --verify --strict "$reza_vst3"
  codesign --verify --strict "$reza_au"
  universal "$reza_vst3/Contents/MacOS/Reza"
  universal "$reza_au/Contents/MacOS/Reza"
  test -x "$CHECK_DIR/reza-au.pkg/Scripts/postinstall"
  test -x "$CHECK_DIR/reza-content.pkg/Scripts/postinstall"
  for doc in LICENSE NOTICE.md LICENSE-CC0; do
    test -s "$reza_support/Docs/Reza/$doc"
  done
  reza_kits="$(find "$reza_support/Reza/Factory/Kits" -name '*.rezakit' -type f | wc -l | tr -d ' ')"
  reza_voices="$(find "$reza_support/Reza/Factory/Voices" -name '*.rezavoice' -type f | wc -l | tr -d ' ')"
  if [ "$reza_kits" -lt 1 ] || [ "$reza_voices" -lt 1 ]; then
    echo "Error: the Reza content package has $reza_kits kits and $reza_voices voices" >&2
    exit 1
  fi
  # Every contract of Reza starts at v1: no kit or voice of another version may ship.
  if find "$reza_support/Reza/Factory/Kits" -name '*.rezakit' -type f -exec grep -L '<REZA version="1"' {} + | grep -q .; then
    echo "Error: a Reza factory kit is not <REZA version=\"1\">" >&2
    exit 1
  fi
  if find "$reza_support/Reza/Factory/Voices" -name '*.rezavoice' -type f -exec grep -L '<REZA_VOICE version="1"' {} + | grep -q .; then
    echo "Error: a Reza factory voice is not <REZA_VOICE version=\"1\">" >&2
    exit 1
  fi
  reza_note="Reza: $reza_kits kits, $reza_voices voices"
else
  for gone in reza-vst3 reza-au reza-content; do
    if [ -e "$CHECK_DIR/$gone.pkg" ]; then
      echo "Error: $gone.pkg is in a package whose Distribution has no Reza choices" >&2
      exit 1
    fi
  done
  reza_note="no Reza"
fi

test -x "$CHECK_DIR/trado-au.pkg/Scripts/postinstall"
test -x "$CHECK_DIR/casal-au.pkg/Scripts/postinstall"

pazo_dir="$CHECK_DIR/pazo.pkg/Payload/Library/Application Support/Valongo Audio/pazo"
test -x "$pazo_dir/install-pazo.sh"
test -x "$CHECK_DIR/pazo.pkg/Scripts/postinstall"
shopt -s nullglob
pazo_whls=("$pazo_dir"/pazo-*.whl)
shopt -u nullglob
if [ "${#pazo_whls[@]}" -ne 1 ]; then
  echo "Error: pazo.pkg must include one pazo-*.whl (found ${#pazo_whls[@]})" >&2
  exit 1
fi
pazo_source="bundled wheel $(basename "${pazo_whls[0]}")"
# Installer documentation must refer to this release. The independently released,
# immutable Pazo wheel may retain a historical installer reference in its metadata.
beta="$(sed -n 's/.*<title>.* Beta \([0-9][0-9]*\)<\/title>.*/\1/p' "$dist")"
if [ -n "$beta" ]; then
  stale="$(cat "$support/Docs/"*.md | grep -oE 'Trado-Casal-macOS-beta[0-9]+' | sort -u | grep -vx "Trado-Casal-macOS-beta$beta" || true)"
  if [ -n "$stale" ]; then
    echo "Error: the package is Beta $beta but its docs name $stale" >&2
    exit 1
  fi
  if [ "${#pazo_whls[@]}" -gt 0 ]; then
    stale_wheel="$(unzip -p "${pazo_whls[0]}" '*.dist-info/METADATA' | grep -oE 'Trado-Casal-macOS-beta[0-9]+' | sort -u | grep -vx "Trado-Casal-macOS-beta$beta" || true)"
    if [ -n "$stale_wheel" ]; then
      echo "Warning: Pazo wheel metadata references historical installer $stale_wheel (package is Beta $beta)" >&2
    fi
  fi
fi
# pazo.pkg must never bundle Mach-O binaries (uv is downloaded on demand by install-pazo.sh).
if find "$pazo_dir" -type f -exec file {} + | grep -q 'Mach-O'; then
  echo "Error: unexpected Mach-O binary found inside pazo.pkg payload" >&2
  exit 1
fi

# Structural hygiene: XAR TOC must not carry build account / filesystem metadata,
# staged Mach-O binaries must carry no N_OSO/N_SO debug paths, and no file may contain /Users/<account>/.
toc_xml="$(mktemp "${TMPDIR:-/tmp}/valongo-pkg-toc.XXXXXX.xml")"
trap 'rm -f "$toc_xml"' EXIT
xar --dump-toc="$toc_xml" -f "$PKG_PATH"
python3 - "$toc_xml" "$CHECK_DIR" <<'EOF'
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

toc_path = Path(sys.argv[1])
check_dir = Path(sys.argv[2])

# 1. XAR TOC must not carry owner, group, xattr, inode, device, or Finder timestamps.
forbidden_tags = {"user", "uid", "group", "gid", "ea", "inode", "deviceno", "FinderCreateTime"}
root = ET.parse(toc_path).getroot()
bad_tags = []
for f in root.iter("file"):
    fname = f.findtext("name") or "?"
    for child in f:
        if child.tag in forbidden_tags:
            bad_tags.append(f"{fname}: <{child.tag}>")
if bad_tags:
    raise SystemExit("Error: .pkg XAR table of contents carries host metadata:\n  " + "\n  ".join(bad_tags[:20]))

# 2. Shipped Mach-O binaries must not retain N_OSO/N_SO debug map paths.
debug_hits = []
user_home_re = re.compile(rb"/Users/(?!Shared(?:/|$))[A-Za-z0-9._-]+/")
path_hits = []

def check_bytes(label: str, data: bytes) -> None:
    m = user_home_re.search(data)
    if m:
        path_hits.append(f"{label}: {m.group(0).decode(errors='replace')}")

check_bytes("table-of-contents.xml", toc_path.read_bytes())
for path in sorted(check_dir.rglob("*")):
    if not path.is_file() or path.is_symlink():
        continue
    rel = str(path.relative_to(check_dir))
    data = path.read_bytes()
    check_bytes(rel, data)
    if path.suffix in (".whl", ".zip"):
        with zipfile.ZipFile(path) as zf:
            for member in zf.namelist():
                check_bytes(f"{rel}/{member}", member.encode() + b"\n" + zf.read(member))
    if data[:4] in (b"\xca\xfe\xba\xbe", b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"):
        nm = subprocess.run(["nm", "-ap", str(path)], capture_output=True, text=True, check=False).stdout
        oso = [line for line in nm.splitlines() if " OSO " in line or " SO " in line]
        if oso:
            debug_hits.append(f"{rel}: {len(oso)} debug-map entries (first: {oso[0].strip()})")

if debug_hits:
    raise SystemExit("Error: shipped binaries still contain debug-map paths (strip -S missing):\n  " + "\n  ".join(debug_hits))
if path_hits:
    raise SystemExit("Error: .pkg contains non-Shared /Users/<account>/ paths:\n  " + "\n  ".join(path_hits[:20]))
EOF

echo "Package layout OK: $PKG_PATH ($preset_count Casal Vital presets; Pazo: $pazo_source; $reza_note)"
