# Trado & Casal by Valongo Audio

**Your instruments. Your DAW. Your creative freedom.**

Free, open-source music plug-ins for your DAW: Casal for chords and bass, Trado for MIDI drums. They emit MIDI only: your own instruments make the sound.

| Plug-in | What it does | Formats & platform | Status |
| --- | --- | --- | --- |
| **[Trado](https://valongoaudio.com/trado/)** | Free MIDI drum sequencer that plays your drum plug-ins. | macOS: VST3 and AU MIDI FX · Windows x64 and Linux x86_64: VST3 | Open Public Beta |
| **[Casal](https://valongoaudio.com/casal/)** | Chords, arpeggios and bass that play any instrument. | macOS: VST3 and AU MIDI FX · Windows x64 and Linux x86_64: VST3 | Open Public Beta |

Both plug-ins ship in one installer for macOS, Windows or Linux, together with the Pazo helpers, Casal's factory presets and, optionally, the Pazo AI assistant and the [Reza](https://github.com/valongo-audio/reza) drum synthesizer. [Download and install](#how-to-get-started).

- **Websites:** [valongoaudio.com/trado](https://valongoaudio.com/trado/) · [valongoaudio.com/casal](https://valongoaudio.com/casal/)
- **Videos:** [Trado demo (0:48)](https://youtu.be/mSPAD9suefk) · [Casal demo (0:48)](https://youtu.be/jU8_kDqUsig) · [macOS installation guide (1:10)](https://youtu.be/iGjTkvrLKTI) · [Windows installation guide (1:10)](https://youtu.be/WnMy7s0UTRU) · [Linux installation guide (1:10)](https://youtu.be/DnnK8dsDZec) · [YouTube channel](https://www.youtube.com/@ValongoAudio)
- **Trado docs:** [Trado User Guide](https://valongoaudio.com/docs/trado/) · [User Guide (repo)](docs/USER-GUIDE-TRADO.md) · [Quick Start (repo)](docs/QUICKSTART-TRADO.md)
- **Casal docs:** [Casal User Guide](https://valongoaudio.com/docs/casal/) · [User Guide (repo)](docs/USER-GUIDE-CASAL.md)
- **Deep dives:** [Polyrhythms, locks & repeatable chance](https://valongoaudio.com/blog/polyrhythms-locks-and-repeatable-chance/) · [Example prompts for Pazo](https://valongoaudio.com/docs/pazo/#example-prompts)

---

## Trado

**From sparse verse to hard-hitting chorus in one XY gesture.** A free MIDI drum sequencer that plays your drum plug-ins.

Program 32-part drum arrangements by hand, or start from 81 Drummer styles and move a pattern musically from a sparse, soft verse to a busy, hard-hitting chorus with one simple XY gesture. Trado sends real MIDI to Logic Drum Kit Designer, BFD, Groove Agent, or any drum instrument in your DAW.

Trado emits MIDI only; it has no built-in sound engine. Your drum plug-in makes the sound.

[![Watch Trado — Free MIDI Drum Sequencer for the Drum Plug-ins You Own (0:48)](https://img.youtube.com/vi/mSPAD9suefk/maxresdefault.jpg)](https://youtu.be/mSPAD9suefk)

- **32 parts & Song Mode:** Arrange song blocks with per-part repeat counts, groove settings, and pattern rate.
- **Per-step editing:** Set velocity, chance, note repeat, accent, flam, conditions, cell locks, and −63 to +63 ms offsets.
- **81 styles & musical dynamics:** Pick a Drummer style or factory song, then pull the groove softer, harder, simpler, or busier in real time on the XY pad — keeping every velocity and kit shift musical. Drag any part or song into your DAW as `.mid`.
- **Built-in & custom note maps:** Ready-to-play maps for Logic Drum Kit Designer, BFD, Groove Agent, MODO DRUM, MY DRUM CORE, Tekno, TR-808/909, and custom kits.

## Casal

**One XY pad. 142 styles. Polyrhythms that play your synths.** Chords, arpeggios and bass that play any instrument.

Chords and bass for the instruments you already own. Pick one of 105 progressions or play your own, choose a voicing and a strum, and let polyrhythmic lanes turn it into a living chord part, arpeggio or bass line. Casal sends real MIDI to any instrument plug-in in your DAW — a synth, sampler, piano or pad. Vital, Surge XT and Arturia have ready-made profiles; nothing is limited to them. Your instrument makes the sound.

Casal emits MIDI only; it has no built-in sound engine. Your instrument makes the sound.

[![Watch Casal — Free Chord, Arp & Bass Sequencer for the Synths You Own (0:48)](https://img.youtube.com/vi/jU8_kDqUsig/maxresdefault.jpg)](https://youtu.be/jU8_kDqUsig)

- **A chord row you can draw or play:** Pick from 105 progressions or click blocks to write your own. Capture chords from a MIDI keyboard, and Casal names whatever you hold.
- **Polyrhythmic lanes:** Gate, two melodies, chance, ratchets, slides, tie, velocity, offsets and CC — each lane with its own length, so a short loop takes bars to repeat.
- **142 styles & an XY pad:** Bass lines, chord comping, arpeggios, melodies and pads in 17 genres. Move the pad from simple to complex and soft to hard, then Reroll for another take. Drag any part into your DAW as `.mid`.
- **Songs with several tracks:** 43 starter songs split chords, bass and lead across Casal instances that share the same chords and parts.

## The XY pad

Both plug-ins generate from a style and a position on the same two axes: left to right goes from simple to complex, bottom to top from soft to hard. Moving it rewrites ordinary, editable steps; locked cells and parts are kept.

| | Where | Host parameters |
| --- | --- | --- |
| Trado | **Drummer** view | *Drummer Complexity*, *Drummer Intensity* |
| Casal | **Compose** view | *Generate Complexity*, *Generate Intensity* |

## Create with Pazo

Develop custom styles or full arrangements in conversation with Claude, Codex, LM Studio or your favorite AI app. Build drum parts, harmony and original synth presets for the tracks open in your DAW, then refine the session while you listen with protection for your manual edits. Pair Trado with [Reza](https://valongoaudio.com/reza/) for drum sound design. See [Pazo](https://valongoaudio.com/pazo/).

### Working with a DAW MCP server

If your DAW has an MCP server connected to your AI app, Pazo can use it to add the Trado and Casal tracks and route them into your instruments, then write into them over Link as usual. Pazo neither bundles nor depends on any DAW MCP server. See [how Pazo works with a DAW MCP server](https://valongoaudio.com/docs/pazo/#working-with-a-daw-mcp-server) and the [list of DAW MCP servers](https://valongoaudio.com/docs/daw-mcp-servers/).

**100% offline, zero telemetry:** Valongo Audio plug-ins have no internet access built in and require no account, activation, or DRM. Pazo runs locally on your computer with whichever AI assistant you choose.

---

## How to get started

### 1. Download & install

Everything comes from the [latest release](https://github.com/valongo-audio/trado-casal/releases/latest): one installer per platform, each with its `.sha256` file. `<N>` in the names below is the beta number.

| Platform | Installer | Plug-in formats | Signature |
| --- | --- | --- | --- |
| macOS 10.15+ (Apple Silicon and Intel) | `Trado-Casal-macOS-beta<N>.pkg` | VST3 and AU | Apple Developer ID signed and notarized |
| Windows, 64-bit (x64) | `Trado-Casal-Windows-x64-beta<N>.exe` | VST3 | Unsigned |
| Linux x86_64 (glibc 2.35 or later) | `Trado-Casal-Linux-x86_64-beta<N>.tar.gz` | VST3 | Unsigned |

See the [code signing policy](CODE_SIGNING_POLICY.md). Please [report](https://github.com/valongo-audio/trado-casal/issues) what you find.

#### macOS

[![Watch the macOS installation guide (1:10)](https://img.youtube.com/vi/iGjTkvrLKTI/maxresdefault.jpg)](https://youtu.be/iGjTkvrLKTI)

Double-click **`Trado-Casal-macOS-beta<N>.pkg`** and follow the macOS Installer. It installs:

- **Trado** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Trado.vst3`
- **Trado MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Trado MIDI.component`
- **Casal** (`VST3`) → `/Library/Audio/Plug-Ins/VST3/Casal.vst3`
- **Casal MIDI** (`AU MIDI FX`) → `/Library/Audio/Plug-Ins/Components/Casal MIDI.component`
- **Pazo local bridge, factory styles, Casal's factory presets & docs** (always installed) → `/Library/Application Support/Valongo Audio/`
- **Pazo — AI assistant** (optional, selected by default, needs internet) → installs [Pazo](https://github.com/valongo-audio/pazo) for your user and adds it to the AI apps it finds
- **Reza** (`VST3` and `AU`, optional, selected by default) → the [drum synthesizer](https://valongoaudio.com/reza/), with its factory kits and voices ([source code](https://github.com/valongo-audio/reza))

The Installer lists every component: untick the plug-ins, formats or Pazo you do not want. The Pazo helpers always install so they stay matched to the plug-in binaries.

To uninstall, run `sudo bash "/Library/Application Support/Valongo Audio/uninstall.sh"`. Your presets, styles and songs in `~/Library/Application Support/Valongo Audio` are never touched.

#### Windows

[![Watch the Windows installation guide (1:10)](https://img.youtube.com/vi/WnMy7s0UTRU/maxresdefault.jpg)](https://youtu.be/WnMy7s0UTRU)

1. Download **`Trado-Casal-Windows-x64-beta<N>.exe`** and its `.sha256` file from the release.
2. Check the download in PowerShell, from the folder that holds it, and compare the result with the `.sha256` file:

   ```powershell
   Get-FileHash -Algorithm SHA256 .\Trado-Casal-Windows-x64-beta*.exe
   ```

3. Run the setup. It is **not code-signed**, so Microsoft Defender SmartScreen may show *Windows protected your PC*. If the file comes from this release and its SHA-256 matches, choose **More info → Run anyway**. The setup asks for administrator rights.

It installs:

- **Trado**, **Casal** and **Reza** (`VST3`) → `C:\Program Files\Common Files\VST3\`
- **Pazo local bridge, factory content & docs** → `C:\ProgramData\Valongo Audio\`. Reza's factory kits and voices are also copied to `%APPDATA%\Valongo Audio\Reza\`
- **Pazo — AI assistant** (optional, needs internet) → installs Pazo for your user and adds it to the AI apps it finds. Its log is `%APPDATA%\Valongo Audio\Pazo\Logs\install.log`; to run that step again: `powershell -ExecutionPolicy Bypass -File "C:\ProgramData\Valongo Audio\pazo\install-pazo.ps1"`

Choose **Custom** in the setup to untick what you do not want.

To uninstall, open **Settings → Apps → Installed apps → Valongo Audio → Uninstall**. Pazo is installed separately for your user: remove it with `pazo setup --uninstall` and then `uv tool uninstall pazo`. Your songs, styles, kits, voices and settings in `%APPDATA%\Valongo Audio` stay.

#### Linux

[![Watch the Linux installation guide (1:10)](https://img.youtube.com/vi/DnnK8dsDZec/maxresdefault.jpg)](https://youtu.be/DnnK8dsDZec)

1. Download **`Trado-Casal-Linux-x86_64-beta<N>.tar.gz`** and its `.sha256` file from the release.
2. Check, unpack and install, **without `sudo`**:

   ```sh
   sha256sum -c Trado-Casal-Linux-x86_64-beta*.tar.gz.sha256
   tar -xzf Trado-Casal-Linux-x86_64-beta*.tar.gz
   cd Trado-Casal-Linux-x86_64-beta*
   ./install-linux.sh
   ```

It installs Trado, Casal and Reza (`VST3`) into `~/.vst3`, and the Pazo helpers and factory content into `~/.local/share/Valongo Audio` (`$XDG_DATA_HOME` if you set it). It asks whether to set up Pazo, which needs an internet connection; `--without-pazo` and `--with-pazo` answer in advance. You need a DAW that loads VST3. On Debian or Ubuntu, if a plug-in does not load:

```sh
sudo apt install libasound2 libfreetype6 libfontconfig1 libx11-6 libxext6 libxrandr2 libxinerama1 libxcursor1
```

To uninstall, run `bash "$HOME/.local/share/Valongo Audio/uninstall-linux.sh"`. It also removes Pazo if the installer set it up (`--keep-pazo` keeps it). Your songs, styles, kits, voices, presets and settings stay.

Restart your DAW after installing, and rescan plug-ins if needed.

### 2. Route Trado and Casal to your instruments

Insert **Trado** ahead of a drum instrument and **Casal** ahead of a synth, piano, or sampler:

The AU MIDI FX versions, and so the Logic Pro and UA LUNA route, are macOS only. On Windows and Linux, use the VST3 route.

| Plug-in format | Where to insert it |
| --- | --- |
| **Trado** / **Casal** (`VST3` effect with MIDI output) | On the same track before your instrument in **Bitwig Studio**, **REAPER**, **MorningDAW**, **Cubase**, or **Fender Studio Pro 8**; or routed via `MIDI From` in **Ableton Live 12** |
| **Trado MIDI** / **Casal MIDI** (`AU MIDI FX`, macOS only) | In the **MIDI FX** slot above your instrument in **Logic Pro** and **UA LUNA** |

See the [Trado User Guide](https://valongoaudio.com/docs/trado/) ([Quick Start](docs/QUICKSTART-TRADO.md)) and the [Casal User Guide](https://valongoaudio.com/docs/casal/) for DAW-by-DAW routing steps, kit note maps, synth profiles, and pairing with [Pazo](https://valongoaudio.com/pazo/).

---

## Build and test from source (developers)

Plugin builds default to version `0.9.0` for development. Release builds set `VALONGO_RELEASE_TAG` before configuring CMake: for example `v1.0.0-beta.25` produces plugin version `0.9.25`. Beta numbers are limited to 1–255 for Audio Unit compatibility. This version alone does not identify a development commit.


CMake fetches JUCE (`8.0.16-security`) automatically on first configuration. Releases also package [Reza](https://github.com/valongo-audio/reza): check it out next to this repository (folder `reza` or `drum-synth`).

**macOS.** Requires Xcode (with license accepted), CMake and Ninja (`brew install cmake ninja`).

```sh
cmake -S . -B build-universal -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64"
cmake --build build-universal --target Trado_All TradoMIDI_All Casal_All CasalMIDI_All pazo_link pazo_midi
bash tools/package-trado-macos-pkg.sh build-universal Release dist --require-universal
```

Or use the Makefile shortcuts: `make build` (host architecture), `make build-universal`, `make package-trado-pkg`, and `make test` (runs the Trado, Casal and Pazo helper test suites).

**Windows.** Requires Visual Studio 2022 or its Build Tools (*Desktop development with C++*), Git and Inno Setup 6.3 or later. This builds the plug-ins and helpers and packages the setup:

```powershell
powershell -ExecutionPolicy Bypass -File tools\package-windows-exe.ps1 -Build
```

**Linux.** The packages to install are listed in [`linux-plugins.yml`](.github/workflows/linux-plugins.yml).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVALONGO_COPY_PLUGINS=OFF
cmake --build build --target Trado_VST3 Casal_VST3 pazo_link pazo_midi
cmake -S ../reza -B ../reza/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVALONGO_COPY_PLUGINS=OFF
cmake --build ../reza/build --target Reza_VST3 reza_factory_kits_install
bash tools/package-linux-tar.sh build dist
```

---

## License, trademarks & contributions

- **Source code and documentation:** [GNU AGPL-3.0-or-later](LICENSE) (`AGPL-3.0-or-later`).
- **Installers and signatures:** [code signing policy](CODE_SIGNING_POLICY.md).
- **Original Trado and Casal factory catalogs** (`styles/`, `songs/factory/`, `casal/data/` and `casal/presets/`): [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (`CC-BY-4.0`).
- **Public schemas** (`docs/*.schema.json` and `casal/docs/*.schema.json`): [MIT](https://opensource.org/licenses/MIT).
- **Third-party kit note maps** (`kits/`): excluded from the grants above; see [NOTICE.md](NOTICE.md) and [kits/NOTICE.md](kits/NOTICE.md).
- **Your music:** 100% yours and royalty-free from Valongo Audio, including for commercial use.
- **Trademarks & PRs:** Valongo Audio, Trado, and Casal marks are reserved — see [TRADEMARK.md](TRADEMARK.md). External pull requests require the Valongo Audio CLA — see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support and warranty

Bug reports and feedback are welcome on [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues) and are handled on a best-effort basis; commercial support is limited and not guaranteed. As stated in the [GNU AGPL-3.0-or-later](LICENSE) license, this software is provided "as is", without warranty of any kind, and Valongo Audio assumes no liability for any damages or loss arising from its use.
