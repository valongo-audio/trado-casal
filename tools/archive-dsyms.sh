#!/usr/bin/env bash
# Generate, verify and zip the .dSYM bundles of a Universal build (M1-33.4).
#
# Usage: tools/archive-dsyms.sh BUILD_DIR OUT_DIR [NAME]
#
# A dSYM only symbolicates the exact binary it was made from (matched by the
# LC_UUID of each architecture), and dsymutil needs the object files that the
# build left behind. Run this right after `make build-universal`, on the same
# machine, and keep the zip with the release: it cannot be rebuilt later.
set -euo pipefail

build="${1:?Usage: archive-dsyms.sh BUILD_DIR OUT_DIR [NAME]}"
out="${2:?Usage: archive-dsyms.sh BUILD_DIR OUT_DIR [NAME]}"
name="${3:-Trado-Casal-macOS}"
build="$(cd "$build" && pwd -P)"
mkdir -p "$out"
out="$(cd "$out" && pwd -P)"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
stage="$work/$name-dSYM"
mkdir -p "$stage"

# Plugin executables (VST3 and AU) and the Pazo helpers shipped with the installer.
binaries=()
while IFS= read -r b; do binaries+=("$b"); done < <(
  find "$build" \( -path '*_artefacts/Release/*' -o -path '*_artefacts/Debug/*' \) \
    -path '*/Contents/MacOS/*' -type f | sort)
for helper in pazo-link pazo-midi; do
  [ -f "$build/$helper" ] && binaries+=("$build/$helper")
done
if [ "${#binaries[@]}" -eq 0 ]; then
  echo "Error: no plugin or helper binaries found under $build" >&2
  exit 1
fi

manifest="$stage/UUIDS.txt"
: > "$manifest"
for bin in "${binaries[@]}"; do
  base="$(basename "$bin")"
  dsym="$stage/$base.dSYM"
  dsymutil "$bin" -o "$dsym" 2>"$work/dsymutil.log" || { cat "$work/dsymutil.log" >&2; exit 1; }
  dwarf="$dsym/Contents/Resources/DWARF/$base"
  if [ ! -s "$dwarf" ]; then
    echo "Error: dsymutil produced no DWARF for $bin (was it built with -g?)" >&2
    cat "$work/dsymutil.log" >&2
    exit 1
  fi
  # The dSYM must carry the same UUID as the binary for every architecture.
  want="$(dwarfdump --uuid "$bin" | awk '{print $2 " " $3}' | sort)"
  have="$(dwarfdump --uuid "$dsym" | awk '{print $2 " " $3}' | sort)"
  if [ "$want" != "$have" ]; then
    echo "Error: UUID mismatch for $base" >&2
    printf 'binary:\n%s\ndSYM:\n%s\n' "$want" "$have" >&2
    exit 1
  fi
  # An empty line table means no file/line information: reject it.
  # (grep -c reads everything: grep -q would close the pipe early and fail under pipefail.)
  tables="$(dwarfdump --debug-line "$dsym" 2>/dev/null | grep -c 'file_names' || true)"
  if [ "${tables:-0}" -eq 0 ]; then
    echo "Error: $base.dSYM has no line table" >&2
    exit 1
  fi
  printf '%s\n' "$base" >> "$manifest"
  dwarfdump --uuid "$dsym" | awk '{printf "  %s %s\n", $2, $3}' >> "$manifest"
  echo "dSYM ok: $base"
done

zip_path="$out/$name.dSYM.zip"
rm -f "$zip_path"
(cd "$work" && ditto -c -k --keepParent "$name-dSYM" "$zip_path")
shasum -a 256 "$zip_path" | tee "$zip_path.sha256"
echo "Archived ${#binaries[@]} binaries -> $zip_path"
