# Trado & Casal by Valongo Audio

**Monorepo for Trado and Casal** — Valongo Audio's two MIDI-only sequencer plug-ins for macOS (VST3 / AU), built with JUCE from one source tree and sharing the Pazo helpers (`pazo-link`, `pazo-midi`).

| Plug-in | What it is | Status |
|---|---|---|
| **Trado** | TR-style drum step sequencer with a style-driven Drummer | Wave 1 Beta |
| **Casal** | Polyrhythmic chord, arpeggio and bass sequencer (`casal/`) — [User Guide](docs/USER-GUIDE-CASAL.md) | Wave 1 Beta |

Both ship in one signed macOS installer, together with the Pazo helpers and Casal's factory Vital presets.

**A free, open-source drum step sequencer and Drummer plug-in for macOS — built for the drum instrument you already love.**

Trado does not lock you into a built-in sample library or sound engine. It emits MIDI only, driving whichever drum plug-in or hardware kit is already on your track: Superior Drummer, Addictive Drums, Groove Agent, BFD, Drum Rack, Kontakt, or your favorite synth drums.

- **Website & downloads:** [valongoaudio.com/trado](https://valongoaudio.com/trado/)
- **Documentation:** [Trado User Guide](https://valongoaudio.com/docs/trado/) · [Quick Start (repo)](docs/QUICKSTART-TRADO.md) · [User Guide (repo)](docs/USER-GUIDE-TRADO.md)
- **Deep dives:** [Why Trado emits MIDI only](https://valongoaudio.com/blog/why-trado-emits-midi-only/) · [Polyrhythms, locks & repeatable chance](https://valongoaudio.com/blog/polyrhythms-locks-and-repeatable-chance/) · [Five drum workflows with Trado & Pazo](https://valongoaudio.com/blog/five-drum-workflows-with-trado-and-pazo/)

---

## What is Trado?

- **TR-style grid with real musical feel:** up to 32 tracks and 64 steps, with per-step velocity, probability, repeats, flams, millisecond timing offsets, and polymetric track lengths.
- **Built-in Drummer with XY pad:** start from **80 original factory styles** or **30 factory songs**, shape complexity and intensity live on the XY pad, then edit any generated hit straight on the grid.
- **Song Mode & MIDI drag:** arrange up to 32 parts in sequence, or drag a single part or the entire song straight onto your DAW timeline as editable MIDI.
- **Plays any drum kit via note maps:** Trado thinks in musical roles (*kick, snare, hat, tom, ride…*), so your grooves translate cleanly to General MIDI or any custom drum plug-in via XML note maps.
- **Optional AI copilot ([Pazo](https://github.com/valongo-audio/pazo)):** connect your own AI assistant locally to write full multi-part `.tradosong` arrangements, custom Drummer styles, kit note maps, and live DAW edits — with zero subscriptions and zero black-box audio.
- **100% offline & private:** no account, no activation, no DRM, no telemetry.

---

## How to get started (macOS Beta 4)

### 1. Download & install

1. Download **`Trado-Casal-macOS-beta4.pkg`** from the [v1.0.0-beta.4 release](https://github.com/valongo-audio/trado-casal/releases/tag/v1.0.0-beta.4).
2. Double-click **`Trado-Casal-macOS-beta4.pkg`** and follow the macOS Installer. It is **signed with an Apple Developer ID and notarized by Apple** (Universal `arm64` + `x86_64`, macOS 10.15+) and installs:
   - **Trado** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Trado.vst3`
   - **Trado MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Trado MIDI.component`
   - **Casal** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Casal.vst3`
   - **Casal MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Casal MIDI.component`
   - **Pazo local bridge, Casal's Vital presets & docs** (always installed) → `/Library/Application Support/Valongo Audio/`
3. Restart your DAW (rescan plug-ins if needed).

Use **Customize** in the Installer to skip a plug-in or format. The Pazo helpers always install, so they match the plug-ins. To uninstall later, run `sudo bash "/Library/Application Support/Valongo Audio/uninstall.sh"` (your presets, styles, and songs in `~/Library/Application Support/Valongo Audio` are never touched).

### 2. Route Trado to your drum instrument

| Plug-in format | Where to insert it |
| --- | --- |
| **Trado** (VST3 effect with MIDI output) | On the same track before your drum instrument in **Bitwig Studio**, **REAPER**, **MorningDAW**, **Cubase**, **Fender Studio Pro 8**, or routed via MIDI From in **Ableton Live 12** |
| **Trado MIDI** (AU MIDI FX) | In the **MIDI FX** slot above your drum instrument in **Logic Pro** and **UA LUNA** |

Casal routes the same way, before your synth or piano instead of the drum instrument (**Casal** VST3 or **Casal MIDI** AU). See the [Casal User Guide](docs/USER-GUIDE-CASAL.md).

See the [Trado User Guide](https://valongoaudio.com/docs/trado/) and [Quick Start](docs/QUICKSTART-TRADO.md) for DAW-by-DAW routing steps, kit maps, and using Trado with [Pazo](https://valongoaudio.com/pazo/).

---

## Build and test from source (developers)

Requires Xcode (with license accepted), CMake, and Ninja (`brew install cmake ninja`). CMake fetches JUCE (`8.0.16-security`) automatically on first configuration.

```sh
cmake -S . -B build-universal -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64"
cmake --build build-universal --target Trado_All TradoMIDI_All pazo_link pazo_midi
bash tools/package-trado-macos-pkg.sh build-universal Release dist --require-universal
```

Run `make test` to execute the automated test suite.

---

## License, trademarks & contributions

- **Source code and documentation:** [GNU AGPL-3.0-or-later](LICENSE).
- **Original factory catalog** (`styles/` and `songs/factory/`): [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (`CC-BY-4.0`).
- **Public schemas** (`docs/*.schema.json`): [MIT](https://opensource.org/licenses/MIT).
- **Third-party kit note maps** (`kits/`): excluded from the grants above; see [NOTICE.md](NOTICE.md) and [kits/NOTICE.md](kits/NOTICE.md).
- **Your music:** 100% yours and royalty-free from Valongo Audio, including for commercial use.
- **Trademarks & PRs:** Valongo Audio, Trado, and Casal marks are reserved — see [TRADEMARK.md](TRADEMARK.md). External pull requests require the Valongo Audio CLA — see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support and warranty

Bug reports and feedback are welcome on [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues) and are handled on a best-effort basis; commercial support is limited and not guaranteed. As stated in the [GNU AGPL-3.0-or-later](LICENSE) license, this software is provided "as is", without warranty of any kind, and Valongo Audio assumes no liability for any damages or loss arising from its use.
