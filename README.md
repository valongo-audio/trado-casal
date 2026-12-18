# Trado & Casal by Valongo Audio

**Open-source MIDI sequencer plug-ins for macOS (`VST3` and `AU MIDI FX`), built with JUCE from a single repository.**

Trado and Casal are MIDI-only composition and performance plug-ins: neither includes a built-in sound engine, and both pass audio through unchanged in VST3 hosts (or run in the MIDI FX slot as Audio Units). They drive the drum instruments, synthesizers, samplers, and pianos already in your DAW, and share the local Pazo helpers (`pazo-link`, `pazo-midi`) for optional AI-assisted editing and offline MIDI rendering.

| Plug-in | Role | Formats & Platform | Status |
| --- | --- | --- | --- |
| **Trado** | Drum step sequencer with style-driven Drummer and 32-part Song Mode | macOS Universal (`arm64` + `x86_64`) · `VST3` / `AU MIDI FX` | Wave 1 Beta |
| **Casal** | Polyrhythmic chord, arpeggio, and bass sequencer (`casal/`) | macOS Universal (`arm64` + `x86_64`) · `VST3` / `AU MIDI FX` | Wave 1 Beta |

Both plug-ins ship in one Apple Developer ID signed and notarized macOS installer, together with the Pazo helpers, Casal's factory Vital presets and, optionally, the Pazo AI assistant and the experimental [Reza](https://github.com/valongo-audio/reza) drum synthesizer.

- **Websites:** [valongoaudio.com/trado](https://valongoaudio.com/trado/) · [valongoaudio.com/casal](https://valongoaudio.com/casal/)
- **Trado docs:** [Trado User Guide](https://valongoaudio.com/docs/trado/) · [User Guide (repo)](docs/USER-GUIDE-TRADO.md) · [Quick Start (repo)](docs/QUICKSTART-TRADO.md)
- **Casal docs:** [Casal User Guide](https://valongoaudio.com/docs/casal/) · [User Guide (repo)](docs/USER-GUIDE-CASAL.md)
- **Deep dives:** [Why Trado emits MIDI only](https://valongoaudio.com/blog/why-trado-emits-midi-only/) · [Polyrhythms, locks & repeatable chance](https://valongoaudio.com/blog/polyrhythms-locks-and-repeatable-chance/) · [Five drum workflows with Trado & Pazo](https://valongoaudio.com/blog/five-drum-workflows-with-trado-and-pazo/)

---

## Trado — MIDI Drum Sequencer & Drummer

Trado is a TR-style drum step sequencer and algorithmic Drummer designed to drive any drum plug-in or hardware kit (Logic Drum Kit Designer, Superior Drummer, Addictive Drums, Groove Agent, BFD, MODO DRUM, Drum Rack, Kontakt, or synth drums) via standard MIDI.

- **TR-style grid with per-step nuance:** up to 32 tracks and 64 steps per part, polymetric track lengths, per-step velocity, probability, note repeats, accents, flams, conditions, cell locks, `−63` to `+63 ms` micro-timing offsets, and CC lanes.
- **Style-driven Drummer & XY pad:** includes **80 original factory styles** (across 20 genres) and **30 factory songs**. Steer complexity and intensity in real time on the XY pad, lock individual hits, or reroll variations — every change writes editable steps straight onto the grid.
- **Song Mode & MIDI export:** arrange up to 32 parts per `.tradosong` with independent bar counts, repeat counts, rate, and groove; drag any part or the entire song directly onto your DAW timeline as `.mid`.
- **Role-based kit mapping:** tracks map by musical role (*kick, snare, hat, tom, ride, crash…*), translating cleanly across General MIDI, **9 factory XML note maps**, and custom `<TRADOKIT>` maps.

## Casal — Polyrhythmic Chord, Arpeggio & Bass Sequencer

Casal is a polyrhythmic harmonic and melodic MIDI sequencer built to drive any synthesizer, piano, or sampler plug-in (such as Vital, Surge XT, or native DAW instruments). It combines a chord progression track, voicing and strum engines, and independent-length step lanes in a single plug-in.

- **Chord row & harmony:** up to 64 chords per part; choose from **105 built-in progressions**, edit chord blocks directly, or capture voicings live from a MIDI keyboard.
- **Three Voice modes (`Play as`):** play the same progression as **Chords** (with **17 voicings**, smooth voice leading, and **34 strum patterns**), **Arpeggio** (chord-following single-note figures), or **Notes** (scale-degree melodies and ostinatos).
- **Polyrhythmic step lanes:** independent lane lengths (1–32 steps) for Gate, dual melodies (Pitch A / Pitch B and Prob A/B), chance, ratchets, slides, ties, velocity, timing offsets, and CC lanes with synth profiles for Vital and Surge XT.
- **Styles, XY pad & multi-track songs:** includes **141 factory styles** (across 17 genres), **42 starter `.casalsong` arrangements**, and **7 factory Vital presets**. Shape density and dynamics live on the XY pad, drag parts out as `.mid`, or share one progression and up to 32 parts across up to 16 linked tracks in a `.casalsong`.

## Shared Architecture & Optional AI Copilot

- **Optional local AI integration ([Pazo](https://github.com/valongo-audio/pazo)):** connect your own MCP-compatible AI assistant locally to author validated `.tradosong` and `.casalsong` arrangements, custom styles, drum note maps, synth presets, and live DAW edits via **Pazo Link**.
- **Offline & self-contained:** runs 100% locally with no account, activation, DRM, or telemetry.

---

## How to get started (macOS Beta 8)

### 1. Download & install

1. Download **`Trado-Casal-macOS-beta8.pkg`** from the [v1.0.0-beta.8 release](https://github.com/valongo-audio/trado-casal/releases/tag/v1.0.0-beta.8).
2. Double-click **`Trado-Casal-macOS-beta8.pkg`** and follow the macOS Installer. It is **signed with an Apple Developer ID and notarized by Apple** (Universal `arm64` + `x86_64`, macOS 10.15+) and installs:
   - **Trado** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Trado.vst3`
   - **Trado MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Trado MIDI.component`
   - **Casal** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Casal.vst3`
   - **Casal MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Casal MIDI.component`
   - **Pazo local bridge, factory styles, Casal's Vital presets & docs** (always installed) → `/Library/Application Support/Valongo Audio/`
   - **Pazo — AI assistant** (optional, selected by default, needs internet) → installs [Pazo](https://github.com/valongo-audio/pazo) for your user and adds it to the AI apps it finds
   - **Reza (Experimental)** (`VST3` and `AU`, optional, selected by default) → a drum synthesizer, with its factory kits and voices ([source code](https://github.com/valongo-audio/reza))
3. Restart your DAW (rescan plug-ins if needed).

> **Upgrading from Beta 6 or earlier?** Projects saved with those versions do not keep the state of Trado and Casal; start new projects with this installer.

The Installer lists every component: untick the plug-ins, formats or Pazo you do not want. The Pazo helpers always install so they stay matched to the plug-in binaries. To uninstall later, run `sudo bash "/Library/Application Support/Valongo Audio/uninstall.sh"` (your presets, styles, and songs in `~/Library/Application Support/Valongo Audio` are never touched).

### 2. Route Trado and Casal to your instruments

Insert **Trado** ahead of a drum instrument and **Casal** ahead of a synth, piano, or sampler:

| Plug-in format | Where to insert it |
| --- | --- |
| **Trado** / **Casal** (`VST3` effect with MIDI output) | On the same track before your instrument in **Bitwig Studio**, **REAPER**, **MorningDAW**, **Cubase**, or **Fender Studio Pro 8**; or routed via `MIDI From` in **Ableton Live 12** |
| **Trado MIDI** / **Casal MIDI** (`AU MIDI FX`) | In the **MIDI FX** slot above your instrument in **Logic Pro** and **UA LUNA** |

See the [Trado User Guide](https://valongoaudio.com/docs/trado/) ([Quick Start](docs/QUICKSTART-TRADO.md)) and the [Casal User Guide](https://valongoaudio.com/docs/casal/) for DAW-by-DAW routing steps, kit note maps, synth profiles, and pairing with [Pazo](https://valongoaudio.com/pazo/).

---

## Build and test from source (developers)

Requires Xcode (with license accepted), CMake, and Ninja (`brew install cmake ninja`). CMake fetches JUCE (`8.0.16-security`) automatically on first configuration.

```sh
cmake -S . -B build-universal -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64"
cmake --build build-universal --target Trado_All TradoMIDI_All Casal_All CasalMIDI_All pazo_link pazo_midi
bash tools/package-trado-macos-pkg.sh build-universal Release dist --require-universal
```

Or use the Makefile shortcuts: `make build` (host architecture), `make build-universal`, `make package-trado-pkg`, and `make test` (runs the Trado, Casal, and Pazo helper test suites).

---

## License, trademarks & contributions

- **Source code and documentation:** [GNU AGPL-3.0-or-later](LICENSE) (`AGPL-3.0-or-later`).
- **Original Trado and Casal factory catalogs** (`styles/`, `songs/factory/`, `casal/data/` and `casal/presets/`): [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (`CC-BY-4.0`).
- **Public schemas** (`docs/*.schema.json` and `casal/docs/*.schema.json`): [MIT](https://opensource.org/licenses/MIT).
- **Third-party kit note maps** (`kits/`): excluded from the grants above; see [NOTICE.md](NOTICE.md) and [kits/NOTICE.md](kits/NOTICE.md).
- **Your music:** 100% yours and royalty-free from Valongo Audio, including for commercial use.
- **Trademarks & PRs:** Valongo Audio, Trado, and Casal marks are reserved — see [TRADEMARK.md](TRADEMARK.md). External pull requests require the Valongo Audio CLA — see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support and warranty

Bug reports and feedback are welcome on [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues) and are handled on a best-effort basis; commercial support is limited and not guaranteed. As stated in the [GNU AGPL-3.0-or-later](LICENSE) license, this software is provided "as is", without warranty of any kind, and Valongo Audio assumes no liability for any damages or loss arising from its use.
