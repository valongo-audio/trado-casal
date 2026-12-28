#!/usr/bin/env bash
# Install uv (if missing), install Pazo with MCP support via uv, and run `pazo setup`.
# Invoked as the desktop user by the macOS .pkg postinstall and by install-linux.sh (and safe to re-run manually).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ "$(uname -s)" = "Darwin" ]; then
  OS_NAME="macOS"
  RETRY_CMD="bash \"/Library/Application Support/Valongo Audio/pazo/install-pazo.sh\""
else
  OS_NAME="Linux"
  RETRY_CMD="bash \"$SCRIPT_DIR/install-pazo.sh\""
fi

FROM_PKG=0
WHEEL_OVERRIDE="${PAZO_WHEEL_SOURCE:-}"
DRY_RUN=0

usage() {
  cat <<'EOF'
Usage:
  bash install-pazo.sh [options]

Options:
  --wheel <path-or-url>   Install Pazo from a specific local .whl path or https:// URL
  --dry-run               Preview `pazo setup` without modifying client configs
  --from-pkg              Internal flag used by the macOS .pkg postinstall
  -h, --help              Show this help message
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --from-pkg)
      FROM_PKG=1
      shift
      ;;
    --wheel)
      [ "$#" -ge 2 ] || { echo "Error: --wheel requires an argument" >&2; exit 1; }
      WHEEL_OVERRIDE="$2"
      shift 2
      ;;
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      usage >&2
      exit 1
      ;;
  esac
done

if [ "$(id -u)" -eq 0 ] && [ "${PAZO_ALLOW_ROOT:-0}" != "1" ]; then
  echo "Error: do not run install-pazo.sh with sudo." >&2
  echo "Run it as your normal $OS_NAME user:" >&2
  echo "  $RETRY_CMD" >&2
  exit 1
fi

export PATH="$HOME/.local/bin:$HOME/.cargo/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin:${PATH:-}"

if [ -n "${PAZO_INSTALL_LOG:-}" ]; then
  mkdir -p "$(dirname "$PAZO_INSTALL_LOG")"
  exec >>"$PAZO_INSTALL_LOG" 2>&1
  echo ""
  echo "=== Pazo $OS_NAME setup started: $(date '+%Y-%m-%d %H:%M:%S %z') (user=$(id -un), home=$HOME) ==="
fi

TMP_WORK="$(mktemp -d "${TMPDIR:-/tmp}/valongo-pazo-install.XXXXXX")"
cleanup() {
  rm -rf "$TMP_WORK"
}
trap cleanup EXIT

find_uv() {
  if command -v uv >/dev/null 2>&1; then
    command -v uv
    return 0
  fi
  for candidate in \
    "$HOME/.local/bin/uv" \
    "/opt/homebrew/bin/uv" \
    "/usr/local/bin/uv" \
    "$HOME/.cargo/bin/uv"; do
    if [ -x "$candidate" ]; then
      printf '%s\n' "$candidate"
      return 0
    fi
  done
  return 1
}

# curl, or wget where a Linux system has no curl.
download_https() {
  if command -v curl >/dev/null 2>&1 || ! command -v wget >/dev/null 2>&1; then
    curl --proto '=https' --tlsv1.2 --fail --show-error --silent --location \
      --connect-timeout 10 --max-time 120 --output "$2" "$1"
  else
    case "$1" in https://*) ;; *) return 1 ;; esac
    wget --https-only --quiet --timeout=120 --output-document="$2" "$1"
  fi
}

resolve_wheel_source() {
  if [ -n "$WHEEL_OVERRIDE" ]; then
    printf '%s\n' "$WHEEL_OVERRIDE"
    return 0
  fi

  local bundled_whl=""
  shopt -s nullglob
  local whls=("$SCRIPT_DIR"/pazo-*.whl)
  shopt -u nullglob
  if [ "${#whls[@]}" -gt 0 ]; then
    bundled_whl="${whls[${#whls[@]}-1]}"
    printf '%s\n' "$bundled_whl"
    return 0
  fi

  if [ -f "$SCRIPT_DIR/pazo-wheel-url.txt" ]; then
    local url
    url="$(grep -Ev '^[[:space:]]*(#|$)' "$SCRIPT_DIR/pazo-wheel-url.txt" | head -n 1 | tr -d '\r')"
    if [ -n "$url" ]; then
      printf '%s\n' "$url"
      return 0
    fi
  fi

  echo "Error: no Pazo wheel (.whl) or pazo-wheel-url.txt found in $SCRIPT_DIR" >&2
  return 1
}

UV_BIN="$(find_uv || true)"
if [ -z "$UV_BIN" ]; then
  UV_INSTALLER_URL="${PAZO_UV_INSTALLER_URL:-https://astral.sh/uv/install.sh}"
  echo "uv not found; downloading the official uv installer from $UV_INSTALLER_URL ..."
  UV_INSTALL_SCRIPT="$TMP_WORK/uv-install.sh"
  if ! download_https "$UV_INSTALLER_URL" "$UV_INSTALL_SCRIPT"; then
    echo "Error: could not download uv (check your internet connection)." >&2
    echo "Trado & Casal plug-ins are still installed. Once online, run:" >&2
    echo "  $RETRY_CMD" >&2
    exit 1
  fi
  if [ ! -s "$UV_INSTALL_SCRIPT" ]; then
    echo "Error: downloaded uv installer was empty." >&2
    exit 1
  fi
  if ! sh "$UV_INSTALL_SCRIPT"; then
    echo "Error: uv installation failed." >&2
    echo "Once online, you can retry with:" >&2
    echo "  $RETRY_CMD" >&2
    exit 1
  fi
  UV_BIN="$(find_uv || true)"
  if [ -z "$UV_BIN" ]; then
    echo "Error: uv installed, but the uv binary could not be located." >&2
    exit 1
  fi
fi

echo "Using uv: $UV_BIN ($("$UV_BIN" --version 2>&1 || true))"

WHEEL_SOURCE="$(resolve_wheel_source)"
IS_LOCAL_WHEEL=0
if [ -f "$WHEEL_SOURCE" ]; then
  IS_LOCAL_WHEEL=1
  # Copy to a space-free temp path so PEP 508 direct references never break on "Application Support".
  TMP_WHL="$TMP_WORK/$(basename "$WHEEL_SOURCE")"
  cp "$WHEEL_SOURCE" "$TMP_WHL"
  PAZO_SPEC="pazo[mcp] @ $TMP_WHL"
  echo "Installing Pazo from bundled wheel: $(basename "$WHEEL_SOURCE")"
else
  PAZO_SPEC="pazo[mcp] @ $WHEEL_SOURCE"
  echo "Installing Pazo from URL: $WHEEL_SOURCE"
fi

UV_INSTALL_ARGS=(
  tool install
  --force
  --no-build
  --reinstall-package pazo
  --python 3.12
)
if [ "$FROM_PKG" -eq 1 ]; then
  UV_INSTALL_ARGS+=(--no-progress)
fi

if ! UV_HTTP_TIMEOUT="${UV_HTTP_TIMEOUT:-30}" "$UV_BIN" "${UV_INSTALL_ARGS[@]}" "$PAZO_SPEC"; then
  if [ "$IS_LOCAL_WHEEL" -eq 1 ]; then
    echo "Online install failed; attempting offline install from local cache..."
    if ! "$UV_BIN" "${UV_INSTALL_ARGS[@]}" --offline "$PAZO_SPEC"; then
      echo "Error: uv tool install failed (internet connection required for first-time Python/dependency download)." >&2
      echo "Trado & Casal plug-ins are still installed. Once online, run:" >&2
      echo "  $RETRY_CMD" >&2
      exit 1
    fi
  else
    echo "Error: uv tool install failed (check your internet connection)." >&2
    echo "Trado & Casal plug-ins are still installed. Once online, run:" >&2
    echo "  $RETRY_CMD" >&2
    exit 1
  fi
fi

# Ensure ~/.local/bin (or UV_TOOL_BIN_DIR) is added to the user's shell PATH for Terminal usage.
"$UV_BIN" tool update-shell >/dev/null 2>&1 || true

PAZO_BIN=""
TOOL_BIN_DIR="$("$UV_BIN" tool dir --bin 2>/dev/null || true)"
for candidate in \
  "${TOOL_BIN_DIR:+$TOOL_BIN_DIR/pazo}" \
  "$HOME/.local/bin/pazo" \
  "$(command -v pazo 2>/dev/null || true)"; do
  if [ -n "$candidate" ] && [ -x "$candidate" ]; then
    PAZO_BIN="$candidate"
    break
  fi
done

if [ -z "$PAZO_BIN" ]; then
  echo "Error: Pazo was installed by uv, but the 'pazo' command could not be found." >&2
  exit 1
fi

SETUP_ARGS=(setup)
if [ "$DRY_RUN" -eq 1 ]; then
  SETUP_ARGS+=(--dry-run)
fi

echo "Running: $PAZO_BIN ${SETUP_ARGS[*]}"
"$PAZO_BIN" "${SETUP_ARGS[@]}"

echo "Pazo installation and setup completed successfully."
