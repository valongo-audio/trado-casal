#!/usr/bin/env bash
# Uninstall system-wide Trado plug-ins and Pazo helpers installed by the macOS .pkg.
# Never deletes user songs, styles, kits, or settings under ~/Library/Application Support/Valongo Audio.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run with sudo:" >&2
  echo "  sudo bash \"$0\"" >&2
  exit 1
fi

rm -rf "/Library/Audio/Plug-Ins/VST3/Trado.vst3"
rm -rf "/Library/Audio/Plug-Ins/Components/Trado MIDI.component"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-link"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-midi"
rm -rf "/Library/Application Support/Valongo Audio/Trado"

# Clean empty parent directories only if nothing else (e.g., Casal or Reza) is installed there.
rmdir "/Library/Application Support/Valongo Audio/bin" 2>/dev/null || true
rmdir "/Library/Application Support/Valongo Audio" 2>/dev/null || true

for pkg_id in \
  com.valongoaudio.trado.vst3.pkg \
  com.valongoaudio.trado.au.pkg \
  com.valongoaudio.trado.pazo-helpers.pkg; do
  pkgutil --forget "$pkg_id" >/dev/null 2>&1 || true
done

killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "Trado system-wide plug-ins and helpers have been removed."
echo "Your user songs, kits, and settings in ~/Library/Application Support/Valongo Audio were kept."
