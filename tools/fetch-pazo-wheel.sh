#!/usr/bin/env bash
# Downloads a Pazo wheel, checks its SHA-256 and prints its path, so that every installer carries Pazo inside.
# Usage: fetch-pazo-wheel.sh URL SHA256 DEST_DIR
set -euo pipefail
[ "$#" -eq 3 ] || { echo "Usage: fetch-pazo-wheel.sh URL SHA256 DEST_DIR" >&2; exit 1; }
url="$1" sha="$2" dest="$3"
case "$url" in https://*) ;; *) echo "Error: the Pazo wheel URL must be https: $url" >&2; exit 1 ;; esac
[[ "$sha" =~ ^[[:xdigit:]]{64}$ ]] || { echo "Error: set PAZO_WHEEL_SHA256 to the SHA-256 of $url" >&2; exit 1; }
name="$(basename "${url%%\?*}")"
case "$name" in pazo-*.whl) ;; *) echo "Error: the URL must end in pazo-*.whl: $url" >&2; exit 1 ;; esac
curl --proto '=https' --fail --show-error --silent --location --retry 3 --output "$dest/$name" "$url"
if command -v sha256sum >/dev/null 2>&1; then actual="$(sha256sum "$dest/$name")"; else actual="$(shasum -a 256 "$dest/$name")"; fi
actual="${actual%% *}"
if [ "$actual" != "$(printf '%s' "$sha" | tr 'A-F' 'a-f')" ]; then
  echo "Error: Pazo wheel SHA-256 mismatch: expected $sha, got $actual" >&2
  rm -f "$dest/$name"
  exit 1
fi
printf '%s\n' "$dest/$name"
