#!/usr/bin/env bash
# Uninstall the system-wide Trado and Casal plug-ins, Pazo helpers, Casal presets,
# and optional Pazo CLI/MCP setup installed by the macOS .pkg.
# Never deletes uv itself or user songs, styles, kits, presets or settings under
# ~/Library/Application Support/Valongo Audio or in the user's Vital folder.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run with sudo:" >&2
  echo "  sudo bash \"$0\"" >&2
  exit 1
fi

# Best-effort user-level Pazo cleanup (unregisters MCP/skills and removes the uv tool; keeps uv itself).
TARGET_USER="${SUDO_USER:-}"
if [ -z "$TARGET_USER" ] || [ "$TARGET_USER" = "root" ]; then
  TARGET_USER="$(stat -f %Su /dev/console 2>/dev/null || true)"
fi
case "$TARGET_USER" in
  ""|root|loginwindow|_mbsetupuser)
    TARGET_USER=""
    ;;
esac

if [ -n "$TARGET_USER" ] && id -u "$TARGET_USER" >/dev/null 2>&1; then
  USER_HOME="$(dscl . -read "/Users/$TARGET_USER" NFSHomeDirectory 2>/dev/null | sed -n 's/^NFSHomeDirectory:[[:space:]]*//p' | head -n 1 || true)"
  if [ -n "$USER_HOME" ] && [ -d "$USER_HOME" ]; then
    sudo -u "$TARGET_USER" -H env HOME="$USER_HOME" USER="$TARGET_USER" LOGNAME="$TARGET_USER" \
      bash -c '
        export PATH="$HOME/.local/bin:$HOME/.cargo/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin"
        if command -v pazo >/dev/null 2>&1; then
          pazo setup --uninstall || true
        fi
        if command -v uv >/dev/null 2>&1; then
          uv tool uninstall pazo >/dev/null 2>&1 || true
        fi
      ' || true
  fi
fi

rm -rf "/Library/Audio/Plug-Ins/VST3/Trado.vst3"
rm -rf "/Library/Audio/Plug-Ins/Components/Trado MIDI.component"
rm -rf "/Library/Audio/Plug-Ins/VST3/Casal.vst3"
rm -rf "/Library/Audio/Plug-Ins/Components/Casal MIDI.component"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-link"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-midi"
rm -rf "/Library/Application Support/Valongo Audio/Casal/Presets"
rm -rf "/Library/Application Support/Valongo Audio/Docs"
rm -rf "/Library/Application Support/Valongo Audio/pazo"
rm -f "/Library/Application Support/Valongo Audio/uninstall.sh"

# Clean empty parent directories only if nothing else (e.g., Reza) is installed there.
rmdir "/Library/Application Support/Valongo Audio/Casal" 2>/dev/null || true
rmdir "/Library/Application Support/Valongo Audio/bin" 2>/dev/null || true
rmdir "/Library/Application Support/Valongo Audio" 2>/dev/null || true

for pkg_id in \
  com.valongoaudio.trado.vst3.pkg \
  com.valongoaudio.trado.au.pkg \
  com.valongoaudio.casal.vst3.pkg \
  com.valongoaudio.casal.au.pkg \
  com.valongoaudio.pazo-helpers.pkg \
  com.valongoaudio.pazo.pkg; do
  pkgutil --forget "$pkg_id" >/dev/null 2>&1 || true
done

killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "Trado, Casal and Pazo system-wide plug-ins, helpers, presets and Pazo CLI setup have been removed."
echo "Your user songs, kits, presets and settings in ~/Library/Application Support/Valongo Audio were kept."
