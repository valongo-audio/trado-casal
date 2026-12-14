# Trado by Valongo Audio

Trado is a macOS step sequencer for the drum instrument you already use. Draw beats on a TR-style grid, or let the built-in Drummer write a groove you can edit step by step. Trado sends MIDI to your instrument, which provides the sound. The VST3 passes any incoming audio through unchanged.

[Trado quick start](docs/QUICKSTART-TRADO.md) · [Trado user guide](docs/USER-GUIDE-TRADO.md) · [Pazo user guide](https://valongoaudio.com/docs/pazo/)

## Install Trado 1.0 Beta 1

Download and unzip [Trado for macOS](https://github.com/valongo-audio/trado-casal/releases/tag/v1.0.0-beta.1). In Terminal, open the extracted folder and run `bash install.sh`. The ZIP includes the VST3, AU MIDI FX and local Pazo helpers for Intel and Apple silicon Macs. Rescan plug-ins in your DAW if needed.

## Get playing

| Plug-in | Where to use it |
| --- | --- |
| **Trado** (VST3 effect with MIDI output) | Bitwig Studio, REAPER, MorningDAW, Cubase, Fender Studio Pro 8 and Ableton Live 12 |
| **Trado MIDI** (AU MIDI FX) | The **MIDI FX** slot above your drum instrument in Logic Pro and UA LUNA |

- Build grooves on a grid with up to 32 tracks and 64 steps. Shape individual hits with velocity, chance, repeats, flams and timing offsets.
- Start with one of 80 factory Drummer styles or 30 factory songs. Use the Drummer's XY pad to change the complexity and intensity, then edit the generated steps on the grid.
- Arrange up to 32 parts and let Song Mode play them in sequence. Drag a part or the whole song into your DAW as editable MIDI.
- Pair Trado with [Pazo](https://valongoaudio.com/pazo/) — its local AI compositional brain — to write full Song Mode arrangements, custom Drummer styles, and live DAW edits, or import song JSON directly via **File → Import song from clipboard**.

## Build and test from source

You need Xcode with its licence accepted, CMake and Ninja (`brew install cmake ninja`). CMake fetches JUCE at tag `8.0.16-security` on first configuration.

To build the Universal Trado plug-ins and make the beta ZIP:

```sh
cmake -S . -B build-universal -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64"
cmake --build build-universal --target Trado_All TradoMIDI_All pazo_link pazo_midi
bash tools/package-trado-macos.sh build-universal Release dist --require-universal
```

Run `make test` for the repository's automated tests.

## Licence

- **Code and documentation** are licensed under [GNU AGPL-3.0-or-later](LICENSE).
- **Original factory musical data** (`styles/` and `songs/factory/`) is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (`CC-BY-4.0`).
- **Public schemas** (`docs/*.schema.json`) are licensed under [MIT](https://opensource.org/licenses/MIT).
- **Third-party kit maps** (`kits/`) are excluded from these licences; see [NOTICE.md](NOTICE.md) and [kits/NOTICE.md](kits/NOTICE.md).
- **Your music** is 100% royalty-free from Valongo Audio, including for commercial use.
- **Trademarks & contributions:** Valongo Audio, Trado, and Casal marks are reserved — see [TRADEMARK.md](TRADEMARK.md). External pull requests require the Valongo Audio CLA — see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support and warranty

Bug reports and feedback are welcome on [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues) and are handled on a best-effort basis; commercial support is limited and not guaranteed. As stated in the [GNU AGPL-3.0-or-later](LICENSE) licence, this software is provided "as is", without warranty of any kind, and Valongo Audio assumes no liability for any damages or loss arising from its use.
