#!/usr/bin/env bash
# Build, optionally sign (Developer ID + Hardened Runtime), and optionally notarize/staple
# the Universal macOS .pkg installer for Trado and Casal (VST3 + AU MIDI FX each), the Pazo local
# helpers, Casal's factory Vital presets, and the optional Pazo AI Orchestrator component.
# With --reza-build it also adds Reza, VST3 and AU, as two ticked choices (like Trado and Casal) plus a hidden content choice that follows them.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PKG_ASSETS="$REPO_ROOT/tools/macos-pkg"

BUILD_DIR="build-universal"
BUILD_TYPE="Release"
OUT_DIR="dist"
POS_INDEX=0

REQUIRE_UNIVERSAL=0
REQUIRE_SIGNED=0
DO_NOTARIZE=0
# What this release is made of: its version and the published Pazo wheel every installer carries.
# shellcheck source=suite-release.env
. "$REPO_ROOT/tools/suite-release.env"
PACKAGE_NAME="${TRADO_PKG_NAME:-Trado-Casal-macOS-beta${SUITE_VERSION##*beta.}}"
PKG_VERSION="${TRADO_PKG_VERSION:-}"
DISPLAY_VERSION="${TRADO_DISPLAY_VERSION:-}"
DEFAULT_PAZO_WHEEL_URL="$SUITE_PAZO_WHEEL_URL"
DEFAULT_PAZO_WHEEL_SHA256="$SUITE_PAZO_WHEEL_SHA256"
PAZO_WHEEL="${PAZO_WHEEL:-}"
PAZO_WHEEL_URL="${PAZO_WHEEL_URL:-}"
CODESIGN_IDENTITY="${CODESIGN_IDENTITY:-}"
INSTALLER_SIGN_IDENTITY="${INSTALLER_SIGN_IDENTITY:-}"
SIGN_KEYCHAIN="${SIGN_KEYCHAIN:-}"
NOTARY_KEYCHAIN_PROFILE="${NOTARY_KEYCHAIN_PROFILE:-}"
NOTARY_KEY_PATH="${NOTARY_KEY_PATH:-}"
NOTARY_KEY_ID="${NOTARY_KEY_ID:-}"
NOTARY_ISSUER_ID="${NOTARY_ISSUER_ID:-}"
NOTARY_APPLE_ID="${NOTARY_APPLE_ID:-}"
NOTARY_TEAM_ID="${NOTARY_TEAM_ID:-}"
NOTARY_PASSWORD="${NOTARY_PASSWORD:-}"
REZA_BUILD="${REZA_BUILD:-}"
REZA_ROOT="${REZA_ROOT:-}"
REZA_KITS_TOOL="${REZA_KITS_TOOL:-}"

usage() {
  cat <<'EOF'
Usage:
  bash tools/package-trado-macos-pkg.sh [BUILD_DIR] [BUILD_TYPE] [OUT_DIR] [options]

Options:
  --name <name>                 Output package basename without .pkg (default: Trado-Casal-macOS-beta<N>, from suite-release.env)
  --pkg-version <x.y.z>         Numeric pkgbuild version (default: CMake project VERSION)
  --display-version <label>     Display version shown in Installer UI (default: derived from --name / --pkg-version)
  --pazo-wheel <path.whl>       Bundle a local Pazo .whl inside the optional Pazo component (or set PAZO_WHEEL)
  --pazo-wheel-url <url>        Download this wheel and bundle it (or set PAZO_WHEEL_URL, with PAZO_WHEEL_SHA256)
  --reza-build <dir>            Add Reza from this Reza build directory (the one that holds
                                Reza_artefacts/<BUILD_TYPE>/{VST3,AU}; use the Universal one for a release), or set REZA_BUILD.
                                Without it the package is the one without Reza.
  --reza-root <dir>             Reza checkout that supplies LICENSE, NOTICE.md and library/ (default: the parent of --reza-build)
  --reza-kits-tool <file>       reza_factory_kits_install, which writes Reza's embedded factory kits as files
                                (default: <reza-root>/build/reza_factory_kits_install)
  --require-universal           Fail unless every binary includes both x86_64 and arm64
  --sign-app <identity>         Developer ID Application signing identity (or set CODESIGN_IDENTITY)
  --sign-installer <identity>   Developer ID Installer signing identity (or set INSTALLER_SIGN_IDENTITY)
  --require-signed              Fail unless both Developer ID identities are provided
  --notarize                    Submit signed .pkg to Apple Notary Service, staple, and verify with spctl
  -h, --help                    Show this help message

Notarization authentication (set one method when using --notarize):
  1. Keychain profile:          NOTARY_KEYCHAIN_PROFILE
  2. App Store Connect API Key: NOTARY_KEY_PATH, NOTARY_KEY_ID, NOTARY_ISSUER_ID
  3. Apple ID:                  NOTARY_APPLE_ID, NOTARY_TEAM_ID, NOTARY_PASSWORD
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --name)
      [ "$#" -ge 2 ] || { echo "Error: --name requires an argument" >&2; exit 1; }
      PACKAGE_NAME="$2"
      shift 2
      ;;
    --pkg-version)
      [ "$#" -ge 2 ] || { echo "Error: --pkg-version requires an argument" >&2; exit 1; }
      PKG_VERSION="$2"
      shift 2
      ;;
    --display-version)
      [ "$#" -ge 2 ] || { echo "Error: --display-version requires an argument" >&2; exit 1; }
      DISPLAY_VERSION="$2"
      shift 2
      ;;
    --pazo-wheel)
      [ "$#" -ge 2 ] || { echo "Error: --pazo-wheel requires an argument" >&2; exit 1; }
      PAZO_WHEEL="$2"
      shift 2
      ;;
    --pazo-wheel-url)
      [ "$#" -ge 2 ] || { echo "Error: --pazo-wheel-url requires an argument" >&2; exit 1; }
      PAZO_WHEEL_URL="$2"
      shift 2
      ;;
    --reza-build)
      [ "$#" -ge 2 ] || { echo "Error: --reza-build requires an argument" >&2; exit 1; }
      REZA_BUILD="$2"
      shift 2
      ;;
    --reza-root)
      [ "$#" -ge 2 ] || { echo "Error: --reza-root requires an argument" >&2; exit 1; }
      REZA_ROOT="$2"
      shift 2
      ;;
    --reza-kits-tool)
      [ "$#" -ge 2 ] || { echo "Error: --reza-kits-tool requires an argument" >&2; exit 1; }
      REZA_KITS_TOOL="$2"
      shift 2
      ;;
    --require-universal)
      REQUIRE_UNIVERSAL=1
      shift
      ;;
    --sign-app)
      [ "$#" -ge 2 ] || { echo "Error: --sign-app requires an argument" >&2; exit 1; }
      CODESIGN_IDENTITY="$2"
      shift 2
      ;;
    --sign-installer)
      [ "$#" -ge 2 ] || { echo "Error: --sign-installer requires an argument" >&2; exit 1; }
      INSTALLER_SIGN_IDENTITY="$2"
      shift 2
      ;;
    --require-signed)
      REQUIRE_SIGNED=1
      shift
      ;;
    --notarize)
      DO_NOTARIZE=1
      REQUIRE_SIGNED=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    -*)
      echo "Unknown option: $1" >&2
      usage >&2
      exit 1
      ;;
    *)
      case "$POS_INDEX" in
        0) BUILD_DIR="$1" ;;
        1) BUILD_TYPE="$1" ;;
        2) OUT_DIR="$1" ;;
        *)
          echo "Unexpected positional argument: $1" >&2
          usage >&2
          exit 1
          ;;
      esac
      POS_INDEX=$((POS_INDEX + 1))
      shift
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

# Reza is optional: with no --reza-build the package is exactly the one without it.
WITH_REZA=0
REZA_VST3_SRC=""
REZA_AU_SRC=""
if [ -n "$REZA_BUILD" ]; then
  WITH_REZA=1
  case "$REZA_BUILD" in
    /*) ;;
    *) REZA_BUILD="$(pwd)/$REZA_BUILD" ;;
  esac
  [ -d "$REZA_BUILD" ] || { echo "Error: --reza-build is not a directory: $REZA_BUILD" >&2; exit 1; }
  REZA_BUILD="$(cd "$REZA_BUILD" && pwd)"
  if [ -z "$REZA_ROOT" ]; then
    REZA_ROOT="$(dirname "$REZA_BUILD")"
  fi
  case "$REZA_ROOT" in
    /*) ;;
    *) REZA_ROOT="$(pwd)/$REZA_ROOT" ;;
  esac
  [ -d "$REZA_ROOT" ] || { echo "Error: --reza-root is not a directory: $REZA_ROOT" >&2; exit 1; }
  REZA_ROOT="$(cd "$REZA_ROOT" && pwd)"
  if [ -z "$REZA_KITS_TOOL" ]; then
    REZA_KITS_TOOL="$REZA_ROOT/build/reza_factory_kits_install"
  fi
  case "$REZA_KITS_TOOL" in
    /*) ;;
    *) REZA_KITS_TOOL="$(pwd)/$REZA_KITS_TOOL" ;;
  esac
  REZA_VST3_SRC="$REZA_BUILD/Reza_artefacts/$BUILD_TYPE/VST3/Reza.vst3"
  REZA_AU_SRC="$REZA_BUILD/Reza_artefacts/$BUILD_TYPE/AU/Reza.component"
elif [ -n "$REZA_ROOT" ] || [ -n "$REZA_KITS_TOOL" ]; then
  echo "Error: --reza-root and --reza-kits-tool need --reza-build." >&2
  exit 1
fi

if [ -n "$PAZO_WHEEL" ] && [ -n "$PAZO_WHEEL_URL" ]; then
  echo "Error: pass either --pazo-wheel or --pazo-wheel-url, not both." >&2
  exit 1
fi

if [ -n "$PAZO_WHEEL" ]; then
  case "$PAZO_WHEEL" in
    /*) ;;
    *) PAZO_WHEEL="$(pwd)/$PAZO_WHEEL" ;;
  esac
  if [ ! -f "$PAZO_WHEEL" ]; then
    echo "Error: --pazo-wheel file does not exist: $PAZO_WHEEL" >&2
    exit 1
  fi
  case "$(basename "$PAZO_WHEEL")" in
    pazo-*.whl) ;;
    *)
      echo "Error: --pazo-wheel filename must match pazo-*.whl (got: $(basename "$PAZO_WHEEL"))" >&2
      exit 1
      ;;
  esac
elif [ -z "$PAZO_WHEEL_URL" ]; then
  PAZO_WHEEL_URL="$DEFAULT_PAZO_WHEEL_URL"
fi

if [ -z "$PKG_VERSION" ]; then
  PKG_VERSION="$(python3 -c '
import pathlib, re, sys
text = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
m = re.search(r"project\s*\(\s*Trado\s+VERSION\s+([0-9]+(?:\.[0-9]+)*)", text)
print(m.group(1) if m else "1.0.0")
' "$REPO_ROOT/CMakeLists.txt")"
fi

if ! printf '%s\n' "$PKG_VERSION" | grep -Eq '^[0-9]+(\.[0-9]+)*$'; then
  echo "Error: --pkg-version must be dot-separated integers (got: $PKG_VERSION)" >&2
  exit 1
fi

if [ -z "$DISPLAY_VERSION" ]; then
  case "$PACKAGE_NAME" in
    *beta*)
      BETA_NUM="${PACKAGE_NAME##*beta}"
      BETA_NUM="${BETA_NUM#.}"
      DISPLAY_VERSION="${PKG_VERSION} Beta ${BETA_NUM}"
      ;;
    *)
      DISPLAY_VERSION="$PKG_VERSION"
      ;;
  esac
fi

if [ -n "$CODESIGN_IDENTITY" ] && [ -z "$INSTALLER_SIGN_IDENTITY" ]; then
  echo "Error: CODESIGN_IDENTITY is set but INSTALLER_SIGN_IDENTITY is empty." >&2
  exit 1
fi
if [ -z "$CODESIGN_IDENTITY" ] && [ -n "$INSTALLER_SIGN_IDENTITY" ]; then
  echo "Error: INSTALLER_SIGN_IDENTITY is set but CODESIGN_IDENTITY is empty." >&2
  exit 1
fi

SIGNED_MODE=0
if [ -n "$CODESIGN_IDENTITY" ] && [ -n "$INSTALLER_SIGN_IDENTITY" ]; then
  SIGNED_MODE=1
elif [ "$REQUIRE_SIGNED" -eq 1 ]; then
  echo "Error: --require-signed / --notarize requires both CODESIGN_IDENTITY (--sign-app) and INSTALLER_SIGN_IDENTITY (--sign-installer)." >&2
  exit 1
fi

NOTARY_ARGS=()
if [ "$DO_NOTARIZE" -eq 1 ]; then
  if [ -n "$NOTARY_KEYCHAIN_PROFILE" ]; then
    NOTARY_ARGS=(--keychain-profile "$NOTARY_KEYCHAIN_PROFILE")
  elif [ -n "$NOTARY_KEY_PATH" ] && [ -n "$NOTARY_KEY_ID" ] && [ -n "$NOTARY_ISSUER_ID" ]; then
    if [ ! -f "$NOTARY_KEY_PATH" ]; then
      echo "Error: NOTARY_KEY_PATH does not exist: $NOTARY_KEY_PATH" >&2
      exit 1
    fi
    NOTARY_ARGS=(--key "$NOTARY_KEY_PATH" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER_ID")
  elif [ -n "$NOTARY_APPLE_ID" ] && [ -n "$NOTARY_TEAM_ID" ] && [ -n "$NOTARY_PASSWORD" ]; then
    NOTARY_ARGS=(--apple-id "$NOTARY_APPLE_ID" --team-id "$NOTARY_TEAM_ID" --password "$NOTARY_PASSWORD")
  else
    echo "Error: --notarize requires NOTARY_KEYCHAIN_PROFILE, App Store Connect API key vars (NOTARY_KEY_PATH/ID/ISSUER_ID), or Apple ID vars." >&2
    exit 1
  fi
fi

VST3_SRC="$BUILD_DIR/Trado_artefacts/$BUILD_TYPE/VST3/Trado.vst3"
AU_SRC="$BUILD_DIR/TradoMIDI_artefacts/$BUILD_TYPE/AU/Trado MIDI.component"
LINK_SRC="$BUILD_DIR/pazo-link"
MIDI_SRC="$BUILD_DIR/pazo-midi"
CASAL_VST3_SRC="$BUILD_DIR/casal/Casal_artefacts/$BUILD_TYPE/VST3/Casal.vst3"
CASAL_AU_SRC="$BUILD_DIR/casal/CasalMIDI_artefacts/$BUILD_TYPE/AU/Casal MIDI.component"
CASAL_VITAL_PRESETS_SRC="$REPO_ROOT/casal/presets/vital"
CASAL_SURGE_PRESETS_SRC="$REPO_ROOT/casal/presets/surge"

for required in \
  "$VST3_SRC" \
  "$AU_SRC" \
  "$LINK_SRC" \
  "$MIDI_SRC" \
  "$CASAL_VST3_SRC" \
  "$CASAL_AU_SRC" \
  "$CASAL_VITAL_PRESETS_SRC" \
  "$CASAL_SURGE_PRESETS_SRC" \
  "$PKG_ASSETS/helpers-scripts/postinstall" \
  "$PKG_ASSETS/Distribution.xml.in" \
  "$PKG_ASSETS/art/welcome.rtfd" \
  "$PKG_ASSETS/art/conclusion.rtfd" \
  "$PKG_ASSETS/art/background.png" \
  "$PKG_ASSETS/art/background-dark.png" \
  "$PKG_ASSETS/au-scripts/postinstall" \
  "$PKG_ASSETS/pazo-scripts/postinstall" \
  "$PKG_ASSETS/install-pazo.sh" \
  "$PKG_ASSETS/uninstall-macos.sh" \
  "$REPO_ROOT/LICENSE" \
  "$REPO_ROOT/NOTICE.md" \
  "$REPO_ROOT/TRADEMARK.md" \
  "$REPO_ROOT/docs/QUICKSTART-TRADO.md"; do
  if [ ! -e "$required" ]; then
    echo "Error: missing required file or build artefact: $required" >&2
    exit 1
  fi
done

if [ "$WITH_REZA" -eq 1 ]; then
  for required in \
    "$REZA_VST3_SRC" \
    "$REZA_AU_SRC" \
    "$REZA_KITS_TOOL" \
    "$REZA_ROOT/LICENSE" \
    "$REZA_ROOT/NOTICE.md" \
    "$REZA_ROOT/library/roms/LICENSE-CC0" \
    "$REZA_ROOT/library/voices" \
    "$PKG_ASSETS/reza-scripts/postinstall" \
    "$PKG_ASSETS/art/welcome-reza.rtfd" \
    "$PKG_ASSETS/art/conclusion-reza.rtfd"; do
    if [ ! -e "$required" ]; then
      echo "Error: missing required Reza file or build artefact: $required" >&2
      exit 1
    fi
  done
  if [ ! -x "$REZA_KITS_TOOL" ]; then
    echo "Error: --reza-kits-tool is not executable: $REZA_KITS_TOOL" >&2
    exit 1
  fi
fi

if [ "$REQUIRE_UNIVERSAL" -eq 1 ]; then
  for bin in \
    "$VST3_SRC/Contents/MacOS/Trado" \
    "$AU_SRC/Contents/MacOS/Trado MIDI" \
    "$CASAL_VST3_SRC/Contents/MacOS/Casal" \
    "$CASAL_AU_SRC/Contents/MacOS/Casal MIDI" \
    "$LINK_SRC" \
    "$MIDI_SRC"; do
    lipo "$bin" -verify_arch x86_64 arm64 || {
      echo "Error: binary is not universal (x86_64 + arm64): $bin" >&2
      exit 1
    }
  done
  if [ "$WITH_REZA" -eq 1 ]; then
    for bin in "$REZA_VST3_SRC/Contents/MacOS/Reza" "$REZA_AU_SRC/Contents/MacOS/Reza"; do
      lipo "$bin" -verify_arch x86_64 arm64 || {
        echo "Error: binary is not universal (x86_64 + arm64): $bin" >&2
        exit 1
      }
    done
  fi
fi

mkdir -p "$OUT_DIR"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/trado-pkg.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

# Every package carries Pazo: a wheel URL is downloaded and verified now, not when the user installs.
if [ -z "$PAZO_WHEEL" ]; then
  wheel_sha="${PAZO_WHEEL_SHA256:-}"
  if [ -z "$wheel_sha" ] && [ "$PAZO_WHEEL_URL" = "$DEFAULT_PAZO_WHEEL_URL" ]; then wheel_sha="$DEFAULT_PAZO_WHEEL_SHA256"; fi
  mkdir "$WORK_DIR/wheel"
  PAZO_WHEEL="$(bash "$(dirname "${BASH_SOURCE[0]}")/fetch-pazo-wheel.sh" "$PAZO_WHEEL_URL" "$wheel_sha" "$WORK_DIR/wheel")"
fi

STAGE_VST3="$WORK_DIR/root-vst3"
STAGE_AU="$WORK_DIR/root-au"
STAGE_CASAL_VST3="$WORK_DIR/root-casal-vst3"
STAGE_CASAL_AU="$WORK_DIR/root-casal-au"
STAGE_HELPERS="$WORK_DIR/root-helpers"
STAGE_PAZO="$WORK_DIR/root-pazo"
STAGE_REZA_VST3="$WORK_DIR/root-reza-vst3"
STAGE_REZA_AU="$WORK_DIR/root-reza-au"
STAGE_REZA_CONTENT="$WORK_DIR/root-reza-content"
STAGE_REZA_SCRIPTS="$WORK_DIR/reza-scripts"
STAGE_AU_SCRIPTS="$WORK_DIR/au-scripts"
STAGE_HELPERS_SCRIPTS="$WORK_DIR/helpers-scripts"
STAGE_PAZO_SCRIPTS="$WORK_DIR/pazo-scripts"
STAGE_RES="$WORK_DIR/resources"
STAGE_PKGS="$WORK_DIR/pkgs"

mkdir -p \
  "$STAGE_VST3/Library/Audio/Plug-Ins/VST3" \
  "$STAGE_AU/Library/Audio/Plug-Ins/Components" \
  "$STAGE_CASAL_VST3/Library/Audio/Plug-Ins/VST3" \
  "$STAGE_CASAL_AU/Library/Audio/Plug-Ins/Components" \
  "$STAGE_HELPERS/Library/Application Support/Valongo Audio/bin" \
  "$STAGE_HELPERS/Library/Application Support/Valongo Audio/Docs" \
  "$STAGE_HELPERS/Library/Application Support/Valongo Audio/Casal/Presets" \
  "$STAGE_PAZO/Library/Application Support/Valongo Audio/pazo" \
  "$STAGE_AU_SCRIPTS" \
  "$STAGE_HELPERS_SCRIPTS" \
  "$STAGE_PAZO_SCRIPTS" \
  "$STAGE_RES" \
  "$STAGE_PKGS"

VST3_STAGED="$STAGE_VST3/Library/Audio/Plug-Ins/VST3/Trado.vst3"
AU_STAGED="$STAGE_AU/Library/Audio/Plug-Ins/Components/Trado MIDI.component"
CASAL_VST3_STAGED="$STAGE_CASAL_VST3/Library/Audio/Plug-Ins/VST3/Casal.vst3"
CASAL_AU_STAGED="$STAGE_CASAL_AU/Library/Audio/Plug-Ins/Components/Casal MIDI.component"
REZA_VST3_STAGED="$STAGE_REZA_VST3/Library/Audio/Plug-Ins/VST3/Reza.vst3"
REZA_AU_STAGED="$STAGE_REZA_AU/Library/Audio/Plug-Ins/Components/Reza.component"
REZA_SUPPORT_STAGED="$STAGE_REZA_CONTENT/Library/Application Support/Valongo Audio"
CASAL_PRESETS_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/Casal/Presets/Vital"
LINK_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/bin/pazo-link"
MIDI_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/bin/pazo-midi"
DOCS_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/Docs"
UNINSTALL_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/uninstall.sh"
PAZO_DIR_STAGED="$STAGE_PAZO/Library/Application Support/Valongo Audio/pazo"

# Copy clean payloads without Finder metadata / resource forks.
ditto --norsrc "$VST3_SRC" "$VST3_STAGED"
ditto --norsrc "$AU_SRC" "$AU_STAGED"
ditto --norsrc "$CASAL_VST3_SRC" "$CASAL_VST3_STAGED"
ditto --norsrc "$CASAL_AU_SRC" "$CASAL_AU_STAGED"
# Casal's factory Vital presets: Pazo's setup copies them into the user's Vital "Casal" bank.
ditto --norsrc "$CASAL_VITAL_PRESETS_SRC" "$CASAL_PRESETS_STAGED"
find "$CASAL_PRESETS_STAGED" -type d -exec chmod 0755 {} +
find "$CASAL_PRESETS_STAGED" -type f -exec chmod 0644 {} +
CASAL_SURGE_STAGED="$STAGE_HELPERS/Library/Application Support/Valongo Audio/Casal/Presets/Surge XT"
ditto --norsrc "$CASAL_SURGE_PRESETS_SRC" "$CASAL_SURGE_STAGED"
find "$CASAL_SURGE_STAGED" -type d -exec chmod 0755 {} +
find "$CASAL_SURGE_STAGED" -type f -exec chmod 0644 {} +
# The factory styles the plug-ins embed, as files for Pazo and the user to read (the plug-ins never read them). Same genre folders as the sources.
stage_styles() {
  local src="$1" dst="$2" rel
  (cd "$src" && find . -type f -name '*.json') | while IFS= read -r rel; do
    mkdir -p "$dst/$(dirname "$rel")"
    cp "$src/$rel" "$dst/$rel"
  done
  find "$dst" -type d -exec chmod 0755 {} +
  find "$dst" -type f -exec chmod 0644 {} +
}
stage_styles "$REPO_ROOT/styles" "$STAGE_HELPERS/Library/Application Support/Valongo Audio/Trado/Styles"
stage_styles "$REPO_ROOT/casal/data/styles" "$STAGE_HELPERS/Library/Application Support/Valongo Audio/Casal/Styles"
cp "$PKG_ASSETS/helpers-scripts/preinstall" "$STAGE_HELPERS_SCRIPTS/preinstall"
cp "$PKG_ASSETS/helpers-scripts/postinstall" "$STAGE_HELPERS_SCRIPTS/postinstall"
chmod 0755 "$STAGE_HELPERS_SCRIPTS/preinstall" "$STAGE_HELPERS_SCRIPTS/postinstall"
cp "$LINK_SRC" "$LINK_STAGED"
cp "$MIDI_SRC" "$MIDI_STAGED"
chmod 0755 "$LINK_STAGED" "$MIDI_STAGED"

cp "$REPO_ROOT/LICENSE" "$DOCS_STAGED/LICENSE"
cp "$REPO_ROOT/NOTICE.md" "$DOCS_STAGED/NOTICE.md"
cp "$REPO_ROOT/TRADEMARK.md" "$DOCS_STAGED/TRADEMARK.md"
cp "$REPO_ROOT/docs/QUICKSTART-TRADO.md" "$DOCS_STAGED/QUICKSTART-TRADO.md"
cp "$PKG_ASSETS/uninstall-macos.sh" "$UNINSTALL_STAGED"
chmod 0644 "$DOCS_STAGED/LICENSE" "$DOCS_STAGED/NOTICE.md" "$DOCS_STAGED/TRADEMARK.md" "$DOCS_STAGED/QUICKSTART-TRADO.md"
chmod 0755 "$UNINSTALL_STAGED"

cp "$PKG_ASSETS/au-scripts/postinstall" "$STAGE_AU_SCRIPTS/postinstall"
chmod 0755 "$STAGE_AU_SCRIPTS/postinstall"

cp "$PKG_ASSETS/install-pazo.sh" "$PAZO_DIR_STAGED/install-pazo.sh"
chmod 0755 "$PAZO_DIR_STAGED/install-pazo.sh"
cp "$PAZO_WHEEL" "$PAZO_DIR_STAGED/$(basename "$PAZO_WHEEL")"
chmod 0644 "$PAZO_DIR_STAGED/$(basename "$PAZO_WHEEL")"
echo "Bundling Pazo wheel: $(basename "$PAZO_WHEEL")"
cp "$PKG_ASSETS/pazo-scripts/postinstall" "$STAGE_PAZO_SCRIPTS/postinstall"
chmod 0755 "$STAGE_PAZO_SCRIPTS/postinstall"

# Reza: the plug-ins, and one content package that a hidden choice installs when either plug-in is ticked. The content package holds the factory kits and
# voices (a master copy under /Library; its postinstall copies them to the desktop user's Reza/{Kits,Voices}/Factory, where
# Reza and Pazo look for them) and Reza's licenses under Docs/Reza.
if [ "$WITH_REZA" -eq 1 ]; then
  mkdir -p \
    "$STAGE_REZA_VST3/Library/Audio/Plug-Ins/VST3" \
    "$STAGE_REZA_AU/Library/Audio/Plug-Ins/Components" \
    "$REZA_SUPPORT_STAGED/Reza/Factory/Kits" \
    "$REZA_SUPPORT_STAGED/Reza/Factory/Voices" \
    "$REZA_SUPPORT_STAGED/Docs/Reza" \
    "$STAGE_REZA_SCRIPTS"
  ditto --norsrc "$REZA_VST3_SRC" "$REZA_VST3_STAGED"
  ditto --norsrc "$REZA_AU_SRC" "$REZA_AU_STAGED"

  # Kits: the plug-in's own writer, so the files are byte for byte what Reza would write itself.
  "$REZA_KITS_TOOL" "$REZA_SUPPORT_STAGED/Reza/Factory/Kits" > /dev/null
  expected_kits="$(find "$REZA_ROOT/library/kits" -name '*.rezakit' -type f | wc -l | tr -d ' ')"
  staged_kits="$(find "$REZA_SUPPORT_STAGED/Reza/Factory/Kits" -name '*.rezakit' -type f | wc -l | tr -d ' ')"
  if [ "$staged_kits" -lt 1 ] || [ "$staged_kits" -ne "$expected_kits" ]; then
    echo "Error: $REZA_KITS_TOOL wrote $staged_kits kits but $REZA_ROOT/library/kits has $expected_kits (build the tool from the same Reza commit)." >&2
    exit 1
  fi
  # Voices: Reza's library files, in the <type>/<id>.rezavoice layout the plug-in uses for Voices/Factory.
  (cd "$REZA_ROOT/library/voices" && find . -type f -name '*.rezavoice') | while IFS= read -r rel; do
    mkdir -p "$REZA_SUPPORT_STAGED/Reza/Factory/Voices/$(dirname "$rel")"
    cp "$REZA_ROOT/library/voices/$rel" "$REZA_SUPPORT_STAGED/Reza/Factory/Voices/$rel"
  done
  staged_voices="$(find "$REZA_SUPPORT_STAGED/Reza/Factory/Voices" -name '*.rezavoice' -type f | wc -l | tr -d ' ')"
  if [ "$staged_voices" -lt 1 ]; then
    echo "Error: no factory voices found in $REZA_ROOT/library/voices" >&2
    exit 1
  fi
  find "$REZA_SUPPORT_STAGED/Reza" -type d -exec chmod 0755 {} +
  find "$REZA_SUPPORT_STAGED/Reza" -type f -exec chmod 0644 {} +

  cp "$REZA_ROOT/LICENSE" "$REZA_SUPPORT_STAGED/Docs/Reza/LICENSE"
  cp "$REZA_ROOT/NOTICE.md" "$REZA_SUPPORT_STAGED/Docs/Reza/NOTICE.md"
  cp "$REZA_ROOT/library/roms/LICENSE-CC0" "$REZA_SUPPORT_STAGED/Docs/Reza/LICENSE-CC0"
  chmod 0755 "$REZA_SUPPORT_STAGED/Docs/Reza"
  chmod 0644 "$REZA_SUPPORT_STAGED/Docs/Reza/LICENSE" "$REZA_SUPPORT_STAGED/Docs/Reza/NOTICE.md" "$REZA_SUPPORT_STAGED/Docs/Reza/LICENSE-CC0"
  cp "$PKG_ASSETS/reza-scripts/postinstall" "$STAGE_REZA_SCRIPTS/postinstall"
  chmod 0755 "$STAGE_REZA_SCRIPTS/postinstall"
  echo "Reza: $staged_kits factory kits, $staged_voices factory voices."
fi

# Strip any extended attributes that would break codesign or leave detritus.
xattr -cr "$STAGE_VST3" "$STAGE_AU" "$STAGE_CASAL_VST3" "$STAGE_CASAL_AU" "$STAGE_HELPERS" "$STAGE_PAZO" 2>/dev/null || true
if [ "$WITH_REZA" -eq 1 ]; then
  xattr -cr "$STAGE_REZA_VST3" "$STAGE_REZA_AU" "$STAGE_REZA_CONTENT" 2>/dev/null || true
fi

# Strip debug map entries (N_OSO/N_SO) from staged binaries before signing so local build paths never ship.
# Original binaries in BUILD_DIR stay untouched for archive-dsyms.sh; strip -S preserves LC_UUID and exports.
echo "Stripping debug symbols from staged binaries..."
strip -S \
  "$VST3_STAGED/Contents/MacOS/Trado" \
  "$AU_STAGED/Contents/MacOS/Trado MIDI" \
  "$CASAL_VST3_STAGED/Contents/MacOS/Casal" \
  "$CASAL_AU_STAGED/Contents/MacOS/Casal MIDI" \
  "$LINK_STAGED" \
  "$MIDI_STAGED"
if [ "$WITH_REZA" -eq 1 ]; then
  strip -S \
    "$REZA_VST3_STAGED/Contents/MacOS/Reza" \
    "$REZA_AU_STAGED/Contents/MacOS/Reza"
fi

sign_item() {
  local target="$1"
  if [ "$SIGNED_MODE" -eq 1 ]; then
    local cs_args=(--force --options runtime --timestamp --sign "$CODESIGN_IDENTITY")
    if [ -n "$SIGN_KEYCHAIN" ]; then
      cs_args+=(--keychain "$SIGN_KEYCHAIN")
    fi
    codesign "${cs_args[@]}" "$target"
    codesign --verify --deep --strict --verbose=2 "$target"
  else
    # Seal bundles/helpers with ad-hoc signature if unsigned or invalid (e.g. JUCE moduleinfo.json).
    if ! codesign --verify --strict "$target" 2>/dev/null; then
      codesign --force --sign - "$target"
    fi
    codesign --verify --strict "$target"
  fi
}

echo "Signing payloads (signed_mode=$SIGNED_MODE)..."
sign_item "$VST3_STAGED"
sign_item "$AU_STAGED"
sign_item "$CASAL_VST3_STAGED"
sign_item "$CASAL_AU_STAGED"
sign_item "$LINK_STAGED"
sign_item "$MIDI_STAGED"
if [ "$WITH_REZA" -eq 1 ]; then
  sign_item "$REZA_VST3_STAGED"
  sign_item "$REZA_AU_STAGED"
fi

# Prevent macOS Installer from relocating plug-in bundles to existing dev/user copies.
make_non_relocatable_plist() {
  local root_dir="$1"
  local plist_out="$2"
  pkgbuild --analyze --root "$root_dir" "$plist_out" >/dev/null
  python3 -c '
import plistlib, sys
p = sys.argv[1]
with open(p, "rb") as f:
    entries = plistlib.load(f)
if not entries:
    raise SystemExit(f"No bundle entries found in {p}")
for entry in entries:
    entry["BundleIsRelocatable"] = False
    entry["BundleIsVersionChecked"] = False
    entry["BundleHasStrictIdentifier"] = True
    entry["BundleOverwriteAction"] = "upgrade"
with open(p, "wb") as f:
    plistlib.dump(entries, f)
' "$plist_out"
}

PLIST_VST3="$WORK_DIR/vst3-components.plist"
PLIST_AU="$WORK_DIR/au-components.plist"
make_non_relocatable_plist "$STAGE_VST3" "$PLIST_VST3"
make_non_relocatable_plist "$STAGE_AU" "$PLIST_AU"
PLIST_CASAL_VST3="$WORK_DIR/casal-vst3-components.plist"
PLIST_CASAL_AU="$WORK_DIR/casal-au-components.plist"
make_non_relocatable_plist "$STAGE_CASAL_VST3" "$PLIST_CASAL_VST3"
make_non_relocatable_plist "$STAGE_CASAL_AU" "$PLIST_CASAL_AU"
if [ "$WITH_REZA" -eq 1 ]; then
  PLIST_REZA_VST3="$WORK_DIR/reza-vst3-components.plist"
  PLIST_REZA_AU="$WORK_DIR/reza-au-components.plist"
  make_non_relocatable_plist "$STAGE_REZA_VST3" "$PLIST_REZA_VST3"
  make_non_relocatable_plist "$STAGE_REZA_AU" "$PLIST_REZA_AU"
fi

echo "Building component packages (version=$PKG_VERSION)..."
pkgbuild \
  --root "$STAGE_VST3" \
  --component-plist "$PLIST_VST3" \
  --identifier com.valongoaudio.trado.vst3.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/trado-vst3.pkg"

pkgbuild \
  --root "$STAGE_AU" \
  --component-plist "$PLIST_AU" \
  --scripts "$STAGE_AU_SCRIPTS" \
  --identifier com.valongoaudio.trado.au.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/trado-au.pkg"

pkgbuild \
  --root "$STAGE_CASAL_VST3" \
  --component-plist "$PLIST_CASAL_VST3" \
  --identifier com.valongoaudio.casal.vst3.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/casal-vst3.pkg"

pkgbuild \
  --root "$STAGE_CASAL_AU" \
  --component-plist "$PLIST_CASAL_AU" \
  --scripts "$STAGE_AU_SCRIPTS" \
  --identifier com.valongoaudio.casal.au.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/casal-au.pkg"

if [ "$WITH_REZA" -eq 1 ]; then
  pkgbuild \
    --root "$STAGE_REZA_VST3" \
    --component-plist "$PLIST_REZA_VST3" \
    --identifier com.valongoaudio.reza.vst3.pkg \
    --version "$PKG_VERSION" \
    --install-location / \
    --ownership recommended \
    "$STAGE_PKGS/reza-vst3.pkg"

  pkgbuild \
    --root "$STAGE_REZA_AU" \
    --component-plist "$PLIST_REZA_AU" \
    --scripts "$STAGE_AU_SCRIPTS" \
    --identifier com.valongoaudio.reza.au.pkg \
    --version "$PKG_VERSION" \
    --install-location / \
    --ownership recommended \
    "$STAGE_PKGS/reza-au.pkg"

  pkgbuild \
    --root "$STAGE_REZA_CONTENT" \
    --scripts "$STAGE_REZA_SCRIPTS" \
    --identifier com.valongoaudio.reza.content.pkg \
    --version "$PKG_VERSION" \
    --install-location / \
    --ownership recommended \
    "$STAGE_PKGS/reza-content.pkg"
fi

pkgbuild \
  --root "$STAGE_HELPERS" \
  --scripts "$STAGE_HELPERS_SCRIPTS" \
  --identifier com.valongoaudio.pazo-helpers.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/pazo-helpers.pkg"

pkgbuild \
  --root "$STAGE_PAZO" \
  --scripts "$STAGE_PAZO_SCRIPTS" \
  --identifier com.valongoaudio.pazo.pkg \
  --version "$PKG_VERSION" \
  --install-location / \
  --ownership recommended \
  "$STAGE_PKGS/pazo.pkg"

# Render Installer UI resources.
render_template() {
  local src="$1"
  local dst="$2"
  python3 -c '
import pathlib, sys
import re
text = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
repls = dict(arg.split("=", 1) for arg in sys.argv[3:])
# Blocks between "reza:begin" and "reza:end" comments stay only when the package has Reza; the markers themselves never do.
with_reza = repls.pop("__WITH_REZA__") == "1"
text = re.sub(r"[ \t]*<!-- reza:begin -->\n(.*?)[ \t]*<!-- reza:end -->\n", lambda m: m.group(1) if with_reza else "", text, flags=re.S)
for k, v in repls.items():
    text = text.replace(k, v)
pathlib.Path(sys.argv[2]).write_text(text, encoding="utf-8")
' "$src" "$dst" "${@:3}"
}

VST3_KBYTES="$(du -sk "$STAGE_VST3" | awk '{print $1}')"
AU_KBYTES="$(du -sk "$STAGE_AU" | awk '{print $1}')"
CASAL_VST3_KBYTES="$(du -sk "$STAGE_CASAL_VST3" | awk '{print $1}')"
CASAL_AU_KBYTES="$(du -sk "$STAGE_CASAL_AU" | awk '{print $1}')"
HELPERS_KBYTES="$(du -sk "$STAGE_HELPERS" | awk '{print $1}')"
PAZO_KBYTES="$(du -sk "$STAGE_PAZO" | awk '{print $1}')"
REZA_VST3_KBYTES=0
REZA_AU_KBYTES=0
REZA_CONTENT_KBYTES=0
if [ "$WITH_REZA" -eq 1 ]; then
  REZA_VST3_KBYTES="$(du -sk "$STAGE_REZA_VST3" | awk '{print $1}')"
  REZA_AU_KBYTES="$(du -sk "$STAGE_REZA_AU" | awk '{print $1}')"
  REZA_CONTENT_KBYTES="$(du -sk "$STAGE_REZA_CONTENT" | awk '{print $1}')"
fi

# Welcome and conclusion pages and window backgrounds (see tools/macos-pkg/make-art.swift).
cp "$PKG_ASSETS/art/background.png" "$PKG_ASSETS/art/background-dark.png" "$STAGE_RES/"
if [ "$WITH_REZA" -eq 1 ]; then
  # The pages that mention Reza, shipped under the names Installer expects.
  cp "$PKG_ASSETS/art/welcome-reza.rtfd" "$STAGE_RES/welcome.rtfd"
  cp "$PKG_ASSETS/art/conclusion-reza.rtfd" "$STAGE_RES/conclusion.rtfd"
else
  cp "$PKG_ASSETS/art/welcome.rtfd" "$PKG_ASSETS/art/conclusion.rtfd" "$STAGE_RES/"
fi

PRODUCTS="Trado, Casal & Pazo"
if [ "$WITH_REZA" -eq 1 ]; then
  PRODUCTS="Trado, Casal, Reza & Pazo"
fi

{
  printf '%s %s — Valongo Audio\n' "$PRODUCTS" "$DISPLAY_VERSION"
  printf '========================================================================\n\n'
  printf 'Software License: GNU Affero General Public License v3.0 or later (AGPL-3.0-or-later)\n'
  printf 'Factory Catalog:  Creative Commons Attribution 4.0 (CC-BY-4.0)\n'
  printf 'Public Schemas:   MIT License\n'
  if [ "$WITH_REZA" -eq 1 ]; then
    printf 'Reza Samples:     The sample tables inside Reza are CC0 1.0 (see Docs/Reza/NOTICE.md and Docs/Reza/LICENSE-CC0).\n'
    printf 'Reza Kits:        The factory kits and voices of Reza are part of Reza (AGPL-3.0-or-later).\n'
  fi
  printf 'Trademarks:       "Valongo Audio", "Trado", "Casal"%s and "Pazo" are trademarks of Valongo Audio (see TRADEMARK.md).\n\n' "$( [ "$WITH_REZA" -eq 1 ] && printf ', "Reza"' )"
  printf 'Your Music & Presets:\n'
  printf '  MIDI files, songs, styles, note maps, audio, and projects you create with %s\n' "$( [ "$WITH_REZA" -eq 1 ] && printf 'Trado, Casal, Reza or Pazo' || printf 'Trado, Casal or Pazo' )"
  printf '  are 100%% yours (personal or commercial, royalty-free, no copyleft obligation).\n\n'
  printf '========================================================================\n\n'
  cat "$REPO_ROOT/LICENSE"
} > "$STAGE_RES/LICENSE.txt"

DIST_XML="$WORK_DIR/Distribution.xml"
render_template "$PKG_ASSETS/Distribution.xml.in" "$DIST_XML" \
  "__WITH_REZA__=$WITH_REZA" \
  "__PRODUCTS__=$(printf '%s' "$PRODUCTS" | sed 's/&/\&amp;/g')" \
  "__DISPLAY_VERSION__=$DISPLAY_VERSION" \
  "__PKG_VERSION__=$PKG_VERSION" \
  "__VST3_KBYTES__=$VST3_KBYTES" \
  "__AU_KBYTES__=$AU_KBYTES" \
  "__CASAL_VST3_KBYTES__=$CASAL_VST3_KBYTES" \
  "__CASAL_AU_KBYTES__=$CASAL_AU_KBYTES" \
  "__HELPERS_KBYTES__=$HELPERS_KBYTES" \
  "__PAZO_KBYTES__=$PAZO_KBYTES" \
  "__REZA_VST3_KBYTES__=$REZA_VST3_KBYTES" \
  "__REZA_AU_KBYTES__=$REZA_AU_KBYTES" \
  "__REZA_CONTENT_KBYTES__=$REZA_CONTENT_KBYTES"

PKG_PATH="$OUT_DIR/$PACKAGE_NAME.pkg"
SHA_PATH="$PKG_PATH.sha256"
rm -f "$PKG_PATH" "$SHA_PATH"

PRODUCTBUILD_ARGS=(
  --distribution "$DIST_XML"
  --resources "$STAGE_RES"
  --package-path "$STAGE_PKGS"
)

echo "Building product archive: $PKG_PATH"
productbuild "${PRODUCTBUILD_ARGS[@]}" "$WORK_DIR/owned.pkg"

# A .pkg is a xar archive, and its table of contents names the account that built each part. Write it again
# keeping only name, type, mode and data, and sign after that: signing does not put the owners back.
mkdir "$WORK_DIR/product"
(cd "$WORK_DIR/product" && xar -xf "$WORK_DIR/owned.pkg" &&
  xar --distribution --compression none -cf "$WORK_DIR/unowned.pkg" -- *)

if [ "$SIGNED_MODE" -eq 1 ]; then
  PRODUCTSIGN_ARGS=(--sign "$INSTALLER_SIGN_IDENTITY" --timestamp)
  if [ -n "$SIGN_KEYCHAIN" ]; then
    PRODUCTSIGN_ARGS+=(--keychain "$SIGN_KEYCHAIN")
  fi
  productsign "${PRODUCTSIGN_ARGS[@]}" "$WORK_DIR/unowned.pkg" "$PKG_PATH"
  echo "Verifying .pkg signature..."
  pkgutil --check-signature "$PKG_PATH"
else
  mv "$WORK_DIR/unowned.pkg" "$PKG_PATH"
fi

if [ "$DO_NOTARIZE" -eq 1 ]; then
  echo "Submitting $PKG_PATH to Apple Notary Service..."
  NOTARY_JSON="$WORK_DIR/notary-result.json"
  if ! xcrun notarytool submit "$PKG_PATH" "${NOTARY_ARGS[@]}" --wait --output-format json > "$NOTARY_JSON"; then
    cat "$NOTARY_JSON" >&2 || true
    SUBMISSION_ID="$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d.get("id",""))' "$NOTARY_JSON" 2>/dev/null || true)"
    if [ -n "$SUBMISSION_ID" ]; then
      echo "Fetching notarization log for submission $SUBMISSION_ID..." >&2
      xcrun notarytool log "$SUBMISSION_ID" "${NOTARY_ARGS[@]}" >&2 || true
    fi
    exit 1
  fi

  NOTARY_STATUS="$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d.get("status",""))' "$NOTARY_JSON")"
  SUBMISSION_ID="$(python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print(d.get("id",""))' "$NOTARY_JSON")"
  echo "Notarization status: $NOTARY_STATUS (id=$SUBMISSION_ID)"
  if [ "$NOTARY_STATUS" != "Accepted" ]; then
    xcrun notarytool log "$SUBMISSION_ID" "${NOTARY_ARGS[@]}" >&2 || true
    echo "Error: notarization did not succeed (status=$NOTARY_STATUS)." >&2
    exit 1
  fi

  echo "Stapling notarization ticket..."
  xcrun stapler staple "$PKG_PATH"
  xcrun stapler validate "$PKG_PATH"

  echo "Checking Gatekeeper assessment..."
  spctl -a -vv -t install "$PKG_PATH"
fi

(cd "$OUT_DIR" && shasum -a 256 "$(basename "$PKG_PATH")" > "$(basename "$SHA_PATH")")

if [ "$SIGNED_MODE" -eq 0 ]; then
  echo ""
  echo "WARNING: $PKG_PATH is UNSIGNED and NOT notarized (local/CI build)."
  echo "         For release distribution, pass --sign-app, --sign-installer, and --notarize."
fi

echo ""
echo "Packaged: $PKG_PATH"
cat "$SHA_PATH"
