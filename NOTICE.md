# Notices

Copyright (C) 2026 Valongo Audio.

## Licensing split (Wave 1)

### Source code and documentation — `AGPL-3.0-or-later`

The source code and documentation are free software under the **GNU Affero General Public License, version 3 or (at your option) any later version** (`AGPL-3.0-or-later`). The full text is in [LICENSE](LICENSE). It covers:

- `Source/` (Trado), `casal/` (Casal, except the factory catalog below), `common/` (code shared by both), `tests/` (including the synthetic test fixtures in `tests/data/kits/`), `tools/`, `cmake/` and the build files.
- The documentation (`docs/` excluding `docs/*.schema.json`, `casal/docs/` excluding `*.schema.json`, `README.md`).

### Original factory catalogs — `CC-BY-4.0`

The original Trado and Casal factory musical data and presets are licensed under the **Creative Commons Attribution 4.0 International** license ([CC-BY-4.0](https://creativecommons.org/licenses/by/4.0/)):

- `styles/`: the 80 original factory styles of the Trado Drummer (JSON, `schema` 1).
- `songs/factory/`: the 30 original factory songs (`.tradosong` JSON, `schema` 1).
- `casal/data/`: the factory styles, progressions, voicings, strums, passing patterns, qualities, synth profiles and songs of Casal (JSON).
- `casal/presets/`: the original factory synth presets of Casal.

Music and MIDI output you create with Trado, Casal and their factory catalogs are 100% royalty-free from Valongo Audio, including for commercial use.

### Public schemas — `MIT`

The public JSON Schema definitions are licensed under the **MIT License** ([MIT](https://opensource.org/licenses/MIT)):

- `docs/*.schema.json` (`docs/style.schema.json`, `docs/song.schema.json`).
- `casal/docs/*.schema.json`.

## What is not covered: third-party kit note maps (`kits/`)

The `kits/` directory holds MIDI note maps of third-party drum engines (XML), authored in Trado's `<TRADOKIT>` format to record factual MIDI note compatibility from manufacturers' documentation or verified engine mappings. **This folder is kept outside the `AGPL-3.0-or-later`, `CC-BY-4.0`, and `MIT` license grants**; see [kits/NOTICE.md](kits/NOTICE.md).

| Folder | What it is | Status |
|---|---|---|
| `kits/` | Note maps of third-party drum engines (9 XML files). | 9 factory XML maps shipped alongside built-in General MIDI in `Source/DrumMap.h`. Engine names remain trademarks of their respective owners. |

## Third-party software

- **[JUCE](https://juce.com) 8.0.16** is downloaded at configure time by CMake `FetchContent` (tag `8.0.16-security`); it is not copied into this repository. JUCE is dual-licensed: AGPLv3 or a commercial license from Raw Material Software Limited. This project uses it under the AGPLv3, which is why the source code is `AGPL-3.0-or-later`. JUCE bundles components of its own with their own licenses; see JUCE's documentation.
- Development tools such as CMake, Ninja, and pluginval are used, not distributed.

## Trademarks

Valongo Audio, Trado, Casal, Reza, and Pazo are names and marks of Valongo Audio. Consistent with Section 7(e) of `AGPL-3.0-or-later`, the license does not grant permission to use Valongo Audio trademarks, trade names, logos, or product names; modified distributions and forks must use a distinct name and branding. See [TRADEMARK.md](TRADEMARK.md).

VST is a trademark of Steinberg Media Technologies GmbH. Audio Units, macOS and Logic Pro are trademarks of Apple Inc. Studio Pro is a trademark of its owner, as are Bitwig Studio (Bitwig GmbH) and Ableton Live (Ableton AG). Names of drum plugins in `kits/` are trademarks of their owners and appear only to identify which engine a note map targets. Casal is inspired by the kind of tool that Seqund (510k Arts / Alexkid) represents; it has its own design, names and texts and is not affiliated with it. All other names belong to their owners.

## Contributions

External contributions are accepted under the Valongo Audio Contributor License Agreement (CLA); see [CONTRIBUTING.md](CONTRIBUTING.md).
