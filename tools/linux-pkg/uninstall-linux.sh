#!/usr/bin/env bash
# Removes what install-linux.sh installed: the plug-ins, helpers, factory content and (if it set it up) Pazo.
# Your songs, styles, kits, voices, presets and settings stay.
set -euo pipefail

KEEP_PAZO=0
case "${1:-}" in
  --keep-pazo) KEEP_PAZO=1 ;;
  "") ;;
  *) echo "Usage: uninstall-linux.sh [--keep-pazo]" >&2; exit 1 ;;
esac

VST3_DIR="$HOME/.vst3"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/Valongo Audio"
MANIFEST="$DATA/install-manifest-linux.txt"
if [ ! -f "$MANIFEST" ]; then
  echo "Nothing to uninstall: no $MANIFEST" >&2
  exit 1
fi

if [ "$KEEP_PAZO" -eq 0 ] && grep -q '^pazo' "$MANIFEST"; then
  export PATH="$HOME/.local/bin:$HOME/.cargo/bin:$PATH"
  if command -v pazo >/dev/null 2>&1; then pazo setup --uninstall || true; fi
  if command -v uv >/dev/null 2>&1; then uv tool uninstall pazo >/dev/null 2>&1 || true; fi
fi

while IFS=$'\t' read -r kind path; do
  # Only inside the two folders the installer writes to.
  case "$path" in
    *..*) continue ;;
    "$VST3_DIR"/*|"$DATA"/*) ;;
    *) continue ;;
  esac
  case "$kind" in
    tree) rm -rf -- "$path" ;;
    file) rm -f -- "$path" ;;
  esac
done <"$MANIFEST"

# Folders left empty. Anything of yours keeps its folder.
for folder in "$DATA/Reza/Kits/Factory" "$DATA/Reza/Voices/Factory"; do
  if [ -d "$folder" ]; then find "$folder" -depth -type d -empty -exec rmdir {} \; ; fi
done
rm -f -- "$MANIFEST"
for folder in "$DATA/bin" "$DATA/Reza/Kits" "$DATA/Reza/Voices" "$DATA/Reza" "$DATA"; do
  rmdir "$folder" 2>/dev/null || true
done

echo "Uninstalled. Your own files stay in $DATA"
