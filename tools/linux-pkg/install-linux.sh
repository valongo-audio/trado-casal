#!/usr/bin/env bash
# Installs Trado, Casal and Reza (VST3), the Pazo helpers and the factory content for the current user. Alpha.
# Run it from the unpacked folder, without sudo. Running it again upgrades; your songs, kits and presets stay.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

usage() {
  cat <<'USAGE'
Usage:
  ./install-linux.sh [options]

Options:
  --with-pazo                 Set up Pazo, the AI orchestrator, without asking (needs an internet connection)
  --without-pazo              Do not set up Pazo
  --pazo-wheel <path-or-url>  Set up Pazo from this .whl (implies --with-pazo)
  -y, --non-interactive       Never ask; Pazo is set up unless --without-pazo
  -h, --help                  Show this help
USAGE
}

WITH_PAZO=""
INTERACTIVE=1
PAZO_WHEEL=""
while [ "$#" -gt 0 ]; do
  case "$1" in
    --with-pazo) WITH_PAZO=1; shift ;;
    --without-pazo) WITH_PAZO=0; shift ;;
    --pazo-wheel)
      [ "$#" -ge 2 ] || { echo "Error: --pazo-wheel requires an argument" >&2; exit 1; }
      PAZO_WHEEL="$2"; WITH_PAZO=1; shift 2 ;;
    -y|--yes|--non-interactive) INTERACTIVE=0; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "Unknown option: $1" >&2; usage >&2; exit 1 ;;
  esac
done

if [ "$(id -u)" -eq 0 ] && [ "${PAZO_ALLOW_ROOT:-0}" != "1" ]; then
  echo "Error: do not run this with sudo: it installs for your user only." >&2
  exit 1
fi
if [ ! -d "$SCRIPT_DIR/vst3" ] || [ ! -d "$SCRIPT_DIR/bin" ]; then
  echo "Error: run this from the unpacked download." >&2
  exit 1
fi

VST3_DIR="$HOME/.vst3"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/Valongo Audio"
MANIFEST="$DATA/install-manifest-linux.txt"
mkdir -p "$VST3_DIR" "$DATA"

# What is installed, one "kind<TAB>path" per line: uninstall-linux.sh removes exactly that.
NEW_MANIFEST="$(mktemp "$DATA/.manifest.XXXXXX")"
trap 'rm -f "$NEW_MANIFEST"' EXIT
record() { printf '%s\t%s\n' "$1" "$2" >>"$NEW_MANIFEST"; }

# Factory files of an earlier version that this one may not have.
if [ -f "$MANIFEST" ]; then
  while IFS=$'\t' read -r kind path; do
    case "$path" in
      *..*) ;;
      "$DATA"/Reza/Kits/Factory/*|"$DATA"/Reza/Voices/Factory/*)
        if [ "$kind" = file ]; then rm -f -- "$path"; fi ;;
    esac
  done <"$MANIFEST"
fi

# Folders the installer owns whole.
replace_tree() {
  rm -rf -- "$2"
  mkdir -p "$(dirname "$2")"
  cp -R "$1" "$2"
  record tree "$2"
}

for bundle in "$SCRIPT_DIR"/vst3/*.vst3; do
  replace_tree "$bundle" "$VST3_DIR/$(basename "$bundle")"
  echo "Installed $VST3_DIR/$(basename "$bundle")"
done

mkdir -p "$DATA/bin"
for helper in "$SCRIPT_DIR"/bin/*; do
  target="$DATA/bin/$(basename "$helper")"
  # Into a new file and renamed over the old one, which may be running.
  cp "$helper" "$target.new"
  chmod 0755 "$target.new"
  mv -f "$target.new" "$target"
  record file "$target"
done

replace_tree "$SCRIPT_DIR/factory" "$DATA/Factory"
replace_tree "$SCRIPT_DIR/docs" "$DATA/Docs"
replace_tree "$SCRIPT_DIR/pazo" "$DATA/pazo"

# Reza and Pazo look for the factory kits and voices in the user's folders.
for kind in Kits Voices; do
  source_dir="$DATA/Factory/Reza/Factory/$kind"
  [ -d "$source_dir" ] || continue
  while IFS= read -r relative; do
    target="$DATA/Reza/$kind/Factory/$relative"
    mkdir -p "$(dirname "$target")"
    cp "$source_dir/$relative" "$target"
    record file "$target"
  done < <(cd "$source_dir" && find . -type f | sed 's|^\./||')
done

cp "$SCRIPT_DIR/uninstall-linux.sh" "$DATA/uninstall-linux.sh"
chmod 0755 "$DATA/uninstall-linux.sh"
record file "$DATA/uninstall-linux.sh"

# An earlier run may have set Pazo up: the uninstaller still has to know.
if [ -f "$MANIFEST" ] && grep -q '^pazo' "$MANIFEST"; then record pazo installed; fi
mv -f "$NEW_MANIFEST" "$MANIFEST"

if [ -z "$WITH_PAZO" ]; then
  WITH_PAZO=1
  if [ "$INTERACTIVE" -eq 1 ] && [ -t 0 ]; then
    printf 'Set up Pazo, the AI orchestrator? It downloads uv and Python packages. [Y/n] '
    read -r answer || answer=""
    case "$answer" in n|N|no|NO) WITH_PAZO=0 ;; esac
  fi
fi

if [ "$WITH_PAZO" -eq 1 ]; then
  pazo_args=()
  if [ -n "$PAZO_WHEEL" ]; then pazo_args=(--wheel "$PAZO_WHEEL"); fi
  if bash "$DATA/pazo/install-pazo.sh" ${pazo_args[@]+"${pazo_args[@]}"}; then
    printf 'pazo\tinstalled\n' >>"$MANIFEST"
  else
    echo "Pazo was not set up. The plug-ins work without it. To retry:" >&2
    echo "  bash \"$DATA/pazo/install-pazo.sh\"" >&2
  fi
fi

echo
echo "Done. Rescan plug-ins in your DAW. To uninstall: bash \"$DATA/uninstall-linux.sh\""
