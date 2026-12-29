#!/usr/bin/env bash
# Packages the Linux x86_64 build (beta) as a .tar.gz with its .sha256: Trado, Casal and Reza (VST3), pazo-link,
# pazo-midi, the factory content and the scripts of tools/linux-pkg.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ASSETS="$REPO_ROOT/tools/linux-pkg"

BUILD_DIR="build"
OUT_DIR="dist"
PACKAGE_NAME=""
REZA_BUILD=""
REZA_ROOT=""
REZA_KITS_TOOL=""
WITHOUT_REZA=0
PAZO_WHEEL=""
PAZO_WHEEL_URL=""
BINARIES_MANIFEST=""

usage() {
  cat <<'USAGE'
Usage:
  bash tools/package-linux-tar.sh [BUILD_DIR] [OUT_DIR] [options]

Options:
  --name <name>            Package and folder name (default: Trado-Casal-Linux-x86_64-beta<N>)
  --reza-build <dir>       Reza build directory (default: <reza-root>/build)
  --reza-root <dir>        Reza checkout (default: ../drum-synth, then ../reza)
  --reza-kits-tool <file>  reza_factory_kits_install (default: <reza-build>/reza_factory_kits_install)
  --without-reza           Package without Reza
  --pazo-wheel <path.whl>  Bundle a local Pazo wheel
  --pazo-wheel-url <url>   Download and bundle this wheel (default: the one of the macOS package;
                           another URL needs PAZO_WHEEL_SHA256)
  --binaries-manifest <f>  CI: binaries.json of the build job; adds docs/build-info.json (needs python3)
USAGE
}

die() { echo "Error: $*" >&2; exit 1; }

POSITIONAL=0
while [ "$#" -gt 0 ]; do
  case "$1" in
    --name|--reza-build|--reza-root|--reza-kits-tool|--pazo-wheel|--pazo-wheel-url|--binaries-manifest)
      [ "$#" -ge 2 ] || die "$1 requires an argument"
      case "$1" in
        --name) PACKAGE_NAME="$2" ;;
        --reza-build) REZA_BUILD="$2" ;;
        --reza-root) REZA_ROOT="$2" ;;
        --reza-kits-tool) REZA_KITS_TOOL="$2" ;;
        --pazo-wheel) PAZO_WHEEL="$2" ;;
        --pazo-wheel-url) PAZO_WHEEL_URL="$2" ;;
        --binaries-manifest) BINARIES_MANIFEST="$2" ;;
      esac
      shift 2 ;;
    --without-reza) WITHOUT_REZA=1; shift ;;
    -h|--help) usage; exit 0 ;;
    -*) usage >&2; die "unknown option $1" ;;
    *)
      case "$POSITIONAL" in
        0) BUILD_DIR="$1" ;;
        1) OUT_DIR="$1" ;;
        *) die "unexpected argument $1" ;;
      esac
      POSITIONAL=$((POSITIONAL + 1)); shift ;;
  esac
done

case "$BUILD_DIR" in /*) ;; *) BUILD_DIR="$REPO_ROOT/$BUILD_DIR" ;; esac
case "$OUT_DIR" in /*) ;; *) OUT_DIR="$REPO_ROOT/$OUT_DIR" ;; esac

VERSION="$(sed -nE 's/^project\(Trado VERSION ([0-9]+(\.[0-9]+)*).*/\1/p' "$REPO_ROOT/CMakeLists.txt" | head -n 1)"
[ -n "$VERSION" ] || die "no version in CMakeLists.txt"
# shellcheck source=suite-release.env
. "$REPO_ROOT/tools/suite-release.env"
[ -n "$PACKAGE_NAME" ] || PACKAGE_NAME="Trado-Casal-Linux-x86_64-beta${SUITE_VERSION##*beta.}"
case "$PACKAGE_NAME" in *[!A-Za-z0-9._-]*|.*) die "unsafe package name: $PACKAGE_NAME" ;; esac
[ -z "$PAZO_WHEEL" ] || [ -z "$PAZO_WHEEL_URL" ] || die "pass --pazo-wheel or --pazo-wheel-url, not both"

PLUGINS=(
  "$BUILD_DIR/Trado_artefacts/Release/VST3/Trado.vst3"
  "$BUILD_DIR/casal/Casal_artefacts/Release/VST3/Casal.vst3"
)
if [ "$WITHOUT_REZA" -eq 0 ]; then
  if [ -z "$REZA_ROOT" ]; then
    for name in drum-synth reza; do
      if [ -f "$REPO_ROOT/../$name/CMakeLists.txt" ]; then REZA_ROOT="$REPO_ROOT/../$name"; break; fi
    done
  fi
  [ -n "$REZA_ROOT" ] || die "no Reza checkout next to this one: pass --reza-root or --without-reza"
  REZA_ROOT="$(cd "$REZA_ROOT" && pwd)"
  [ -n "$REZA_BUILD" ] || REZA_BUILD="$REZA_ROOT/build"
  REZA_BUILD="$(cd "$REZA_BUILD" && pwd)"
  [ -n "$REZA_KITS_TOOL" ] || REZA_KITS_TOOL="$REZA_BUILD/reza_factory_kits_install"
  [ -x "$REZA_KITS_TOOL" ] || die "missing Reza kits tool: $REZA_KITS_TOOL"
  PLUGINS+=("$REZA_BUILD/Reza_artefacts/Release/VST3/Reza.vst3")
fi

# An ELF header's e_machine field (bytes 18 and 19) is 0x3e on x86-64.
require_x86_64() {
  [ -f "$1" ] || die "missing build output: $1"
  [ "$(od -An -tx1 -j18 -N2 "$1" | tr -d ' \n')" = "3e00" ] || die "not an x86_64 Linux binary: $1"
}
for plugin in "${PLUGINS[@]}"; do
  require_x86_64 "$plugin/Contents/x86_64-linux/$(basename "$plugin" .vst3).so"
done
require_x86_64 "$BUILD_DIR/pazo-link"
require_x86_64 "$BUILD_DIR/pazo-midi"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
STAGE="$WORK/$PACKAGE_NAME"
mkdir -p "$STAGE/vst3" "$STAGE/bin" "$STAGE/factory" "$STAGE/docs" "$STAGE/pazo"

for plugin in "${PLUGINS[@]}"; do cp -R "$plugin" "$STAGE/vst3/"; done
cp "$BUILD_DIR/pazo-link" "$BUILD_DIR/pazo-midi" "$STAGE/bin/"

# Copies the files matching a name pattern, keeping their subfolders.
copy_tree() {
  local source="$1" target="$2" pattern="$3" relative count=0
  [ -d "$source" ] || die "missing folder: $source"
  while IFS= read -r relative; do
    mkdir -p "$target/$(dirname "$relative")"
    cp "$source/$relative" "$target/$relative"
    count=$((count + 1))
  done < <(cd "$source" && find . -type f -name "$pattern" ! -name .DS_Store | sed 's|^\./||')
  [ "$count" -gt 0 ] || die "no $pattern files in $source"
}
copy_tree "$REPO_ROOT/styles" "$STAGE/factory/Trado/Styles" '*.json'
copy_tree "$REPO_ROOT/casal/data/styles" "$STAGE/factory/Casal/Styles" '*.json'
copy_tree "$REPO_ROOT/casal/presets/vital" "$STAGE/factory/Casal/Presets/Vital" '*'
copy_tree "$REPO_ROOT/casal/presets/surge" "$STAGE/factory/Casal/Presets/Surge XT" '*'
cp "$REPO_ROOT/LICENSE" "$REPO_ROOT/NOTICE.md" "$REPO_ROOT/TRADEMARK.md" "$REPO_ROOT/docs/QUICKSTART-TRADO.md" "$STAGE/docs/"

if [ "$WITHOUT_REZA" -eq 0 ]; then
  kits="$STAGE/factory/Reza/Factory/Kits"
  mkdir -p "$kits" "$STAGE/docs/Reza"
  # The plug-in's own writer, so the files are byte for byte what Reza would write itself.
  "$REZA_KITS_TOOL" "$kits" >/dev/null
  expected="$(find "$REZA_ROOT/library/kits" -name '*.rezakit' -type f | wc -l | tr -d ' ')"
  written="$(find "$kits" -name '*.rezakit' -type f | wc -l | tr -d ' ')"
  if [ "$written" -lt 1 ] || [ "$written" -ne "$expected" ]; then
    die "$REZA_KITS_TOOL wrote $written kits but library/kits has $expected (build the tool from the same Reza commit)"
  fi
  copy_tree "$REZA_ROOT/library/voices" "$STAGE/factory/Reza/Factory/Voices" '*.rezavoice'
  cp "$REZA_ROOT/LICENSE" "$REZA_ROOT/NOTICE.md" "$REZA_ROOT/library/roms/LICENSE-CC0" "$STAGE/docs/Reza/"
fi

cp "$REPO_ROOT/tools/macos-pkg/install-pazo.sh" "$STAGE/pazo/"
if [ -n "$PAZO_WHEEL" ]; then
  [ -f "$PAZO_WHEEL" ] || die "no such wheel: $PAZO_WHEEL"
  case "$(basename "$PAZO_WHEEL")" in pazo-*.whl) ;; *) die "the wheel must be named pazo-*.whl" ;; esac
  cp "$PAZO_WHEEL" "$STAGE/pazo/"
else
  default_url="$SUITE_PAZO_WHEEL_URL"
  default_sha="$SUITE_PAZO_WHEEL_SHA256"
  [ -n "$PAZO_WHEEL_URL" ] || PAZO_WHEEL_URL="$default_url"
  wheel_sha="${PAZO_WHEEL_SHA256:-}"
  if [ -z "$wheel_sha" ] && [ "$PAZO_WHEEL_URL" = "$default_url" ]; then wheel_sha="$default_sha"; fi
  bash "$REPO_ROOT/tools/fetch-pazo-wheel.sh" "$PAZO_WHEEL_URL" "$wheel_sha" "$STAGE/pazo" >/dev/null
fi

# Which run compiled these binaries, and which wheel the archive carries (E88.2).
if [ -n "$BINARIES_MANIFEST" ]; then
  python3 -I "$REPO_ROOT/tools/ci_binaries.py" build-info --manifest "$BINARIES_MANIFEST" \
    --wheel "$STAGE/pazo/"pazo-*.whl --package "$PACKAGE_NAME" --out "$STAGE/docs/build-info.json"
fi

cp "$ASSETS/install-linux.sh" "$ASSETS/uninstall-linux.sh" "$ASSETS/README-LINUX-BETA.txt" "$STAGE/"

# The same modes whatever the umask and the checkout.
chmod -R u=rwX,go=rX "$STAGE"
chmod 0755 "$STAGE/install-linux.sh" "$STAGE/uninstall-linux.sh" "$STAGE/pazo/install-pazo.sh" "$STAGE/bin/"*

mkdir -p "$OUT_DIR"
ARCHIVE="$OUT_DIR/$PACKAGE_NAME.tar.gz"
tar -czf "$ARCHIVE" --owner=0 --group=0 --numeric-owner -C "$WORK" "$PACKAGE_NAME"
(cd "$OUT_DIR" && sha256sum "$PACKAGE_NAME.tar.gz" >"$PACKAGE_NAME.tar.gz.sha256")
if [ -n "$BINARIES_MANIFEST" ]; then cp "$STAGE/docs/build-info.json" "$OUT_DIR/$PACKAGE_NAME.build-info.json"; fi

echo "Packaged: $ARCHIVE"
cat "$ARCHIVE.sha256"
