#!/usr/bin/env bash
# Build one signed, notarized release from clean Trado/Casal and Reza commits.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
reza="$(cd "${REZA_ROOT:-$root/../drum-synth}" && pwd -P)"
: "${VERSION:?Set VERSION, for example 1.0.0-beta.10}"
: "${PAZO_WHEEL:?Set PAZO_WHEEL to the verified wheel}"
: "${PAZO_WHEEL_SHA256:?Set PAZO_WHEEL_SHA256 to its expected SHA-256}"
: "${CODESIGN_IDENTITY:?Set CODESIGN_IDENTITY}"
: "${INSTALLER_SIGN_IDENTITY:?Set INSTALLER_SIGN_IDENTITY}"
: "${NOTARY_KEYCHAIN_PROFILE:?Set NOTARY_KEYCHAIN_PROFILE}"
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+-beta\.([0-9]+)$ ]]; then
  echo "Error: VERSION must have the form 1.0.0-beta.10" >&2; exit 1
fi
name="Trado-Casal-macOS-beta${BASH_REMATCH[1]}"
if [[ ! "$PAZO_WHEEL_SHA256" =~ ^[[:xdigit:]]{64}$ ]]; then
  echo "Error: PAZO_WHEEL_SHA256 must contain 64 hexadecimal digits" >&2; exit 1
fi
wheel="$(cd "$(dirname "$PAZO_WHEEL")" && pwd -P)/$(basename "$PAZO_WHEEL")"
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
trado_commit="$(git -C "$root" rev-parse HEAD)"
reza_commit="$(git -C "$reza" rev-parse HEAD)"
printf '%s  %s\n' "$PAZO_WHEEL_SHA256" "$wheel" | shasum -a 256 -c -
make -C "$root" test
make -C "$reza" test
make -C "$root" build-universal
make -C "$reza" build-universal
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
