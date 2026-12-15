#!/usr/bin/env bash
# Uninstall the system-wide Trado and Casal plug-ins, Pazo helpers and Casal presets installed by the macOS .pkg.
# Never deletes user songs, styles, kits, presets or settings under ~/Library/Application Support/Valongo Audio
# or in the user's Vital folder.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
  echo "Please run with sudo:" >&2
  echo "  sudo bash \"$0\"" >&2
  exit 1
fi

rm -rf "/Library/Audio/Plug-Ins/VST3/Trado.vst3"
rm -rf "/Library/Audio/Plug-Ins/Components/Trado MIDI.component"
rm -rf "/Library/Audio/Plug-Ins/VST3/Casal.vst3"
rm -rf "/Library/Audio/Plug-Ins/Components/Casal MIDI.component"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-link"
rm -f "/Library/Application Support/Valongo Audio/bin/pazo-midi"
rm -rf "/Library/Application Support/Valongo Audio/Casal/Presets"
rm -rf "/Library/Application Support/Valongo Audio/Docs"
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
  com.valongoaudio.pazo-helpers.pkg; do
  pkgutil --forget "$pkg_id" >/dev/null 2>&1 || true
done

killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "Trado and Casal system-wide plug-ins, helpers and presets have been removed."
echo "Your user songs, kits, presets and settings in ~/Library/Application Support/Valongo Audio were kept."
