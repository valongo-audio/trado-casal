#!/usr/bin/env bash
# Build one signed, notarized .pkg from clean Trado/Casal and Reza commits.
# Usage: bash tools/release-macos-pkg.sh [--check]
# --check runs every precondition and stops before compiling. Everything has a default: the version and the
# published Pazo wheel of tools/suite-release.env, the signing identities of the keychain and the
# valongo-notary profile. release.py gives VERSION and, as PAZO_WHEEL with PAZO_WHEEL_SHA256, the wheel that
# the CI run of the release built.
# It replaces the plug-ins in ~/Library/Audio/Plug-Ins with the ones it packages, to validate exactly those.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
reza="$(cd "${REZA_ROOT:-$root/../drum-synth}" && pwd -P)"
# shellcheck source=suite-release.env
. "$root/tools/suite-release.env"
VERSION="${VERSION:-$SUITE_VERSION}" # release.py gives it: the file says what the last release was
CHECK_ONLY=0
case "${1:-}" in
  "") ;;
  --check) CHECK_ONLY=1 ;;
  *) echo "Error: unknown option $1" >&2; exit 1 ;;
esac
# The one identity of this kind in the keychain; with none or several, say which variable to set.
identity() {
  local found
  found="$(security find-identity -v | sed -nE "s/.*\"($1: [^\"]*)\".*/\\1/p" | sort -u)"
  if [ -z "$found" ] || [ "$(printf '%s\n' "$found" | wc -l | tr -d ' ')" != 1 ]; then
    echo "Error: expected one '$1' identity; set $2" >&2; return 1
  fi
  printf '%s\n' "$found"
}
CODESIGN_IDENTITY="${CODESIGN_IDENTITY:-$(identity 'Developer ID Application' CODESIGN_IDENTITY)}"
INSTALLER_SIGN_IDENTITY="${INSTALLER_SIGN_IDENTITY:-$(identity 'Developer ID Installer' INSTALLER_SIGN_IDENTITY)}"
NOTARY_KEYCHAIN_PROFILE="${NOTARY_KEYCHAIN_PROFILE:-valongo-notary}"
export CODESIGN_IDENTITY INSTALLER_SIGN_IDENTITY NOTARY_KEYCHAIN_PROFILE
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+-beta\.([0-9]+)$ ]]; then
  echo "Error: VERSION must have the form 1.0.0-beta.11" >&2; exit 1
fi
name="Trado-Casal-macOS-beta${BASH_REMATCH[1]}"
check_clean() {
  local repo="$1"
  if [ -n "$(git -C "$repo" status --porcelain --untracked-files=normal)" ]; then
    echo "Error: uncommitted changes in $repo" >&2
    git -C "$repo" status --short >&2
    exit 1
  fi
}
check_clean "$root"
check_clean "$reza"
if [ -z "${PAZO_WHEEL:-}" ]; then
  # A published wheel, built by public CI: never one compiled here.
  rm -rf "$root/dist/pazo"
  mkdir -p "$root/dist/pazo"
  PAZO_WHEEL="$(bash "$root/tools/fetch-pazo-wheel.sh" "$SUITE_PAZO_WHEEL_URL" "$SUITE_PAZO_WHEEL_SHA256" "$root/dist/pazo")"
  PAZO_WHEEL_SHA256="$SUITE_PAZO_WHEEL_SHA256"
fi
: "${PAZO_WHEEL_SHA256:?Set PAZO_WHEEL_SHA256 to the SHA-256 of PAZO_WHEEL}"
if [[ ! "$PAZO_WHEEL_SHA256" =~ ^[[:xdigit:]]{64}$ ]]; then
  echo "Error: PAZO_WHEEL_SHA256 must contain 64 hexadecimal digits" >&2; exit 1
fi
wheel="$(cd "$(dirname "$PAZO_WHEEL")" && pwd -P)/$(basename "$PAZO_WHEEL")"
printf '%s  %s\n' "$PAZO_WHEEL_SHA256" "$wheel" | shasum -a 256 -c -
# Fail here, not after the build, if Apple would reject the credentials.
xcrun notarytool history --keychain-profile "$NOTARY_KEYCHAIN_PROFILE" >/dev/null ||
  { echo "Error: notary profile $NOTARY_KEYCHAIN_PROFILE does not work" >&2; exit 1; }
if [ "$CHECK_ONLY" -eq 1 ]; then echo "Ready to build $name with $(basename "$wheel")"; exit 0; fi
trado_commit="$(git -C "$root" rev-parse HEAD)"
reza_commit="$(git -C "$reza" rev-parse HEAD)"
# release.py sets it when both test suites have just passed on these same commits.
if [ -z "${SUITE_TESTS_PASSED:-}" ]; then
  make -C "$root" test
  make -C "$reza" test
fi
export VALONGO_RELEASE_TAG="$VERSION"
make -C "$root" build-universal
make -C "$reza" build-universal
# Validate exactly what gets packaged: put these bundles where macOS looks, over any other local build.
plugins="$HOME/Library/Audio/Plug-Ins"
for bundle in "$root/build-universal/Trado_artefacts/Release/VST3/Trado.vst3" \
              "$root/build-universal/casal/Casal_artefacts/Release/VST3/Casal.vst3" \
              "$root/build-universal/TradoMIDI_artefacts/Release/AU/Trado MIDI.component" \
              "$root/build-universal/casal/CasalMIDI_artefacts/Release/AU/Casal MIDI.component" \
              "$reza/build-universal/Reza_artefacts/Release/VST3/Reza.vst3" \
              "$reza/build-universal/Reza_artefacts/Release/AU/Reza.component"; do
  [ -d "$bundle" ] || { echo "Error: missing build output: $bundle" >&2; exit 1; }
  case "$bundle" in *.vst3) destination="$plugins/VST3" ;; *) destination="$plugins/Components" ;; esac
  mkdir -p "$destination"
  rm -rf "${destination:?}/$(basename "$bundle")"
  ditto "$bundle" "$destination/$(basename "$bundle")"
done
make -C "$root" validate-installed
make -C "$reza" validate-installed
cmake --build "$reza/build-universal" --target reza_factory_kits_install
check_clean "$root"
check_clean "$reza"
[ "$(git -C "$root" rev-parse HEAD)" = "$trado_commit" ]
[ "$(git -C "$reza" rev-parse HEAD)" = "$reza_commit" ]
printf '%s  %s\n' "$PAZO_WHEEL_SHA256" "$wheel" | shasum -a 256 -c -
unset PAZO_WHEEL_URL VERIFY_THIN
bash "$root/tools/package-trado-macos-pkg.sh" "$root/build-universal" Release "$root/dist" \
  --name "$name" --pazo-wheel "$wheel" --reza-build "$reza/build-universal" \
  --reza-root "$reza" --reza-kits-tool "$reza/build-universal/reza_factory_kits_install" \
  --require-universal --require-signed --notarize
bash "$root/tools/verify-macos-pkg.sh" "$root/dist/$name.pkg"
printf '\nTrado/Casal commit: %s\nReza commit: %s\nPackage: %s\n' "$trado_commit" "$reza_commit" "$root/dist/$name.pkg"
shasum -a 256 "$root/dist/$name.pkg"
