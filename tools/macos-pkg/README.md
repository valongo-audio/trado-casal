# macOS `.pkg` Installer, Signing & Notarization

`tools/package-trado-macos-pkg.sh` assembles a Universal (`x86_64` + `arm64`) multi-component macOS installer (`.pkg`) for Trado and Casal containing:

1. **Trado VST3** (`com.valongoaudio.trado.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Trado.vst3`
2. **Trado MIDI AU** (`com.valongoaudio.trado.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Trado MIDI.component`
3. **Casal VST3** (`com.valongoaudio.casal.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Casal.vst3`
4. **Casal MIDI AU** (`com.valongoaudio.casal.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Casal MIDI.component`
5. **Pazo Local Bridge, Factory Styles, Presets & Docs** (`com.valongoaudio.pazo-helpers.pkg`, required) → `/Library/Application Support/Valongo Audio/` with `bin/{pazo-link,pazo-midi}`, `{Trado,Casal}/Styles/<genre>/` (the factory styles the plug-ins embed, as files Pazo and the user can read; a `preinstall` removes those two folders first, so no dropped style stays), `Casal/Presets/{Vital,Surge XT}/` (factory presets copied into the desktop user's `Casal` banks by the installer, without overwriting existing files; `pazo setup` can also install them), `Docs/{LICENSE,NOTICE.md,TRADEMARK.md,QUICKSTART-TRADO.md}` and `uninstall.sh`
6. **Reza**, only when the script gets `--reza-build` (see section 5): **Reza — VST3** (`com.valongoaudio.reza.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Reza.vst3` and **Reza — Audio Unit** (`com.valongoaudio.reza.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Reza.component`, both **ticked by default, like Trado and Casal**, signed like the other plug-ins. Each choice holds only its own plug-in package. A third, hidden choice (`choice_reza_content`, no checkbox) holds the content package, `com.valongoaudio.reza.content.pkg`, and follows them: installed once when either Reza choice is ticked, skipped when neither is (no package is shared between visible choices, which Installer handles badly): Reza's factory kits and voices (a master copy in `/Library/Application Support/Valongo Audio/Reza/Factory/{Kits,Voices}`, which its `postinstall` copies, as the desktop user and never as `root`, to `~/Library/Application Support/Valongo Audio/Reza/{Kits,Voices}/Factory`, the folders Reza and Pazo read; only those two `Factory` folders are replaced), and `LICENSE`, `NOTICE.md` and `LICENSE-CC0` under `Docs/Reza/`. Without `--reza-build` none of this exists in the package and the installer is the one it always was.
7. **Pazo AI Orchestrator (MCP Server & Skills)** (`com.valongoaudio.pazo.pkg`, optional, selected by default) → `/Library/Application Support/Valongo Audio/pazo/` with `install-pazo.sh` and a bundled `pazo-*.whl`: the local one (`--pazo-wheel`), or the one downloaded and verified at package time from the default URL or `--pazo-wheel-url` (with `PAZO_WHEEL_SHA256`). Its `postinstall` runs `install-pazo.sh` as the active desktop user (never as `root`) to download `uv` if missing, run `uv tool install --python 3.12 "pazo[mcp] @ ..."`, and run `pazo setup`. If the Mac is offline, `postinstall` logs a warning to `~/Library/Logs/Valongo Audio/pazo-install.log` and exits `0` so Trado & Casal still install; the user can run `install-pazo.sh` later once online.

The AU packages (Trado, Casal and Reza) run a `postinstall` that refreshes `AudioComponentRegistrar`. The plug-in packages disable macOS bundle relocation (`BundleIsRelocatable=false`) and the product declares `hostArchitectures="x86_64,arm64"`, so Apple Silicon Macs never prompt for Rosetta 2. The helpers choice is `enabled="false"`: it always installs, so `pazo-link` and `pazo-midi` always come from the same build as the plug-ins. `pazo.pkg` never bundles `uv` or any Mach-O binaries, keeping notarization clean.

The installer art and pages live in `tools/macos-pkg/art/`: a light and a dark window background, and the welcome (with its banner) and conclusion pages as single-file RTFD, because Installer drops images from HTML pages. Their text is in `tools/macos-pkg/make-art.swift`; after editing it or the product screenshots, run `swift tools/macos-pkg/make-art.swift` and commit the result (it re-renders the PNGs and pages, whose bytes differ on every run: restore with `git checkout` the files whose text you did not change, and delete the `banner*.png` files it leaves). `welcome-reza.rtfd` and `conclusion-reza.rtfd` include Reza, with a three-card banner on the welcome page; the script uses them, renamed, only when it is given `--reza-build`. The customize screen is always shown, so the optional Pazo component is visible. If Pazo's setup fails, its `postinstall` opens a text note with the command to retry.

`tools/verify-macos-pkg.sh <pkg>` expands a built package and checks that layout (components, required helpers choice, Universal binaries, signatures, factory styles, presets, docs, uninstaller; with Reza, its two ticked choices, the hidden content choice, content package, licenses and kits and voices in `version="1"`, and without Reza, that nothing of it is there). The public macOS plug-in workflow runs it. A local test package built on one architecture needs `VERIFY_THIN=1` to pass the Universal check; never use it for a release.

## 1. Local unsigned build (testing)

```bash
make package-trado-pkg
```

This builds `dist/Trado-Casal-macOS-beta14.pkg` and `dist/Trado-Casal-macOS-beta14.pkg.sha256` without Developer ID signatures.

### Adding Reza

```bash
bash tools/package-trado-macos-pkg.sh build-universal Release dist \
  --reza-build ../drum-synth/build-universal \
  --name Trado-Casal-macOS-beta14 --require-universal
```

- `--reza-build <dir>` is Reza's build directory, the one that holds `Reza_artefacts/<BUILD_TYPE>/{VST3,AU}` (`make build-universal` in the Reza checkout; use that one for a release so `--require-universal` also checks Reza). Also `REZA_BUILD`.
- `--reza-root <dir>` is the Reza checkout that supplies `LICENSE`, `NOTICE.md`, `library/roms/LICENSE-CC0` and `library/voices` (default: the parent of `--reza-build`). Also `REZA_ROOT`.
- `--reza-kits-tool <file>` is `reza_factory_kits_install`, which writes Reza's embedded factory kits as files, byte for byte what the plug-in would write (default: `<reza-root>/build/reza_factory_kits_install`; `make build` in the Reza checkout builds it). Build it from the same Reza commit as the plug-ins: the script fails if it writes a different number of kits than `library/kits` holds. Also `REZA_KITS_TOOL`.
- Reza's choices are signed with the same identities as the rest, and the Welcome, license and conclusion pages mention Reza.
- Pazo needs no helper of Reza's own to work: `pazo-reza` (offline render, design V125) is not built yet, and Pazo falls back to the Reza Audio Unit for `validate_audio` and renders. It is not part of the package.

### Clean install on your own Mac

```bash
bash tools/clean-install-macos.sh            # newest .pkg in dist/
bash tools/clean-install-macos.sh --dry-run  # only show what it would do
```

It uninstalls, moves the per-user plug-in copies left by `make build` to `~/Library/Application Support/Valongo Audio/plugin-backup/`, clears the Audio Unit and Pazo caches, installs the package and compares the installed plug-ins with its payload. Close the DAW first. User songs, styles, kits and presets are not touched.

## 2. One-time Apple Developer setup (for signed & notarized releases)

1. In [Apple Developer Certificates](https://developer.apple.com/account/resources/certificates/list), create and install into your login keychain:
   - **Developer ID Application** certificate (signs `Trado.vst3`, `Trado MIDI.component`, `Casal.vst3`, `Casal MIDI.component`, `pazo-link`, `pazo-midi` with Hardened Runtime)
   - **Developer ID Installer** certificate (signs the final `.pkg`)
2. Verify both identities are visible:
   ```bash
   security find-identity -v -p basic | grep "Developer ID"
   ```
3. Store a `notarytool` credential profile once (recommended: App Store Connect API Key or Apple ID + app-specific password):
   ```bash
   # Option A — App Store Connect API Key (.p8 downloaded from App Store Connect → Users & Access → Integrations)
   xcrun notarytool store-credentials "valongo-notary" \
     --key ~/path/to/AuthKey_XXXXXXXXXX.p8 \
     --key-id XXXXXXXXXX \
     --issuer XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX

   # Option B — Apple ID + app-specific password
   xcrun notarytool store-credentials "valongo-notary" \
     --apple-id "you@example.com" \
     --team-id "YOURTEAMID"
   ```

## 3. Build a signed release locally

From clean, committed Trado/Casal and Reza checkouts, supply a previously downloaded Pazo wheel and its independently verified SHA-256. Signing identities and the notary profile are supplied in the environment, never committed to a file:

```bash
CODESIGN_IDENTITY="Developer ID Application: Your Name (YOURTEAMID)" \
INSTALLER_SIGN_IDENTITY="Developer ID Installer: Your Name (YOURTEAMID)" \
NOTARY_KEYCHAIN_PROFILE="valongo-notary" \
PAZO_WHEEL="/path/to/pazo-1.0.0b23-py3-none-any.whl" \
PAZO_WHEEL_SHA256="<sha256 from the release SHA256SUMS.txt>" \
make release-pkg VERSION=1.0.0-beta.14
```

`REZA_ROOT` optionally selects the Reza checkout (default: `../drum-synth`). The command rejects uncommitted changes in either checkout, verifies the wheel, tests both projects, builds their Universal plug-ins and Reza's factory-kits tool, signs and notarizes the package, and runs `verify-macos-pkg.sh`. It prints both source commits, the package path and its SHA-256. The build targets install plug-ins in the current user's Library as part of compilation.

## 4. Unsigned CI installer

The public macOS plug-in workflow checks out Reza at the full SHA in `SUITE_REZA_COMMIT` (`tools/suite-release.env`), builds its Universal plug-ins and factory-kits tool, and includes them in the unsigned installer checked by `verify-macos-pkg.sh`. The job uses no signing secrets. Its 90-minute timeout provides margin for the extra build; its actual duration is recorded by GitHub Actions.
