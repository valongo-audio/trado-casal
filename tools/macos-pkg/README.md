# macOS `.pkg` Installer, Signing & Notarization

`tools/package-trado-macos-pkg.sh` assembles a Universal (`x86_64` + `arm64`) multi-component macOS installer (`.pkg`) for Trado and Casal containing:

1. **Trado VST3** (`com.valongoaudio.trado.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Trado.vst3`
2. **Trado MIDI AU** (`com.valongoaudio.trado.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Trado MIDI.component`
3. **Casal VST3** (`com.valongoaudio.casal.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Casal.vst3`
4. **Casal MIDI AU** (`com.valongoaudio.casal.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Casal MIDI.component`
5. **Pazo Local Bridge, Factory Styles, Presets & Docs** (`com.valongoaudio.pazo-helpers.pkg`, required) → `/Library/Application Support/Valongo Audio/` with `bin/{pazo-link,pazo-midi}`, `{Trado,Casal}/Styles/<genre>/` (the factory styles the plug-ins embed, as files Pazo and the user can read; a `preinstall` removes those two folders first, so no dropped style stays), `Casal/Presets/Vital/` (Casal's factory Vital presets; `pazo setup` copies them into the user's Vital `Casal` bank), `Docs/{LICENSE,NOTICE.md,TRADEMARK.md,QUICKSTART-TRADO.md}` and `uninstall.sh`
6. **Reza (Experimental)**, only when the script gets `--reza-build` (see section 5): **Reza — VST3** (`com.valongoaudio.reza.vst3.pkg`) → `/Library/Audio/Plug-Ins/VST3/Reza.vst3` and **Reza — Audio Unit** (`com.valongoaudio.reza.au.pkg`) → `/Library/Audio/Plug-Ins/Components/Reza.component`, both **ticked by default, like Trado and Casal**, signed like the other plug-ins. Each choice holds only its own plug-in package. A third, hidden choice (`choice_reza_content`, no checkbox) holds the content package, `com.valongoaudio.reza.content.pkg`, and follows them: installed once when either Reza choice is ticked, skipped when neither is (no package is shared between visible choices, which Installer handles badly): Reza's factory kits and voices (a master copy in `/Library/Application Support/Valongo Audio/Reza/Factory/{Kits,Voices}`, which its `postinstall` copies, as the desktop user and never as `root`, to `~/Library/Application Support/Valongo Audio/Reza/{Kits,Voices}/Factory`, the folders Reza and Pazo read; only those two `Factory` folders are replaced), and `LICENSE`, `NOTICE.md` and `LICENSE-CC0` under `Docs/Reza/`. Without `--reza-build` none of this exists in the package and the installer is the one it always was.
7. **Pazo AI Orchestrator (MCP Server & Skills)** (`com.valongoaudio.pazo.pkg`, optional, selected by default) → `/Library/Application Support/Valongo Audio/pazo/` with `install-pazo.sh` and either a bundled `pazo-*.whl` (`--pazo-wheel`) or `pazo-wheel-url.txt` (`--pazo-wheel-url`). Its `postinstall` runs `install-pazo.sh` as the active desktop user (never as `root`) to download `uv` if missing, run `uv tool install --python 3.12 "pazo[mcp] @ ..."`, and run `pazo setup`. If the Mac is offline, `postinstall` logs a warning to `~/Library/Logs/Valongo Audio/pazo-install.log` and exits `0` so Trado & Casal still install; the user can run `install-pazo.sh` later once online.

The AU packages (Trado, Casal and Reza) run a `postinstall` that refreshes `AudioComponentRegistrar`. The plug-in packages disable macOS bundle relocation (`BundleIsRelocatable=false`) and the product declares `hostArchitectures="x86_64,arm64"`, so Apple Silicon Macs never prompt for Rosetta 2. The helpers choice is `enabled="false"`: it always installs, so `pazo-link` and `pazo-midi` always come from the same build as the plug-ins. `pazo.pkg` never bundles `uv` or any Mach-O binaries, keeping notarization clean.

The installer art and pages live in `tools/macos-pkg/art/`: a light and a dark window background, and the welcome (with its banner) and conclusion pages as single-file RTFD, because Installer drops images from HTML pages. Their text is in `tools/macos-pkg/make-art.swift`; after editing it or the product screenshots, run `swift tools/macos-pkg/make-art.swift` and commit the result (it re-renders the PNGs and pages, whose bytes differ on every run: restore with `git checkout` the files whose text you did not change, and delete the `banner.png` it leaves). `welcome-reza.rtfd` and `conclusion-reza.rtfd` are the same pages with the Reza (Experimental) text; the script uses them, renamed, only when it is given `--reza-build`. The customize screen is always shown, so the optional Pazo component is visible. If Pazo's setup fails, its `postinstall` opens a text note with the command to retry.

`tools/verify-macos-pkg.sh <pkg>` expands a built package and checks that layout (components, required helpers choice, Universal binaries, signatures, factory styles, presets, docs, uninstaller; with Reza, its two ticked choices, the hidden content choice, content package, licenses and kits and voices in `version="1"`, and without Reza, that nothing of it is there). Both workflows run it. A local test package built on one architecture needs `VERIFY_THIN=1` to pass the Universal check; never use it for a release.

## 1. Local unsigned build (testing)

```bash
make package-trado-pkg
```

This builds `dist/Trado-Casal-macOS-beta8.pkg` and `dist/Trado-Casal-macOS-beta8.pkg.sha256` without Developer ID signatures.

### Adding Reza (Experimental)

```bash
bash tools/package-trado-macos-pkg.sh build-universal Release dist \
  --reza-build ../drum-synth/build-universal \
  --name Trado-Casal-macOS-beta8 --require-universal
```

- `--reza-build <dir>` is Reza's build directory, the one that holds `Reza_artefacts/<BUILD_TYPE>/{VST3,AU}` (`make build-universal` in the Reza checkout; use that one for a release so `--require-universal` also checks Reza). Also `REZA_BUILD`.
- `--reza-root <dir>` is the Reza checkout that supplies `LICENSE`, `NOTICE.md`, `library/roms/LICENSE-CC0` and `library/voices` (default: the parent of `--reza-build`). Also `REZA_ROOT`.
- `--reza-kits-tool <file>` is `reza_factory_kits_install`, which writes Reza's embedded factory kits as files, byte for byte what the plug-in would write (default: `<reza-root>/build/reza_factory_kits_install`; `make build` in the Reza checkout builds it). Build it from the same Reza commit as the plug-ins: the script fails if it writes a different number of kits than `library/kits` holds. Also `REZA_KITS_TOOL`.
- Reza's choices are signed with the same identities as the rest, and the Welcome, license and conclusion pages mention Reza and the agreed text: *Experimental: the sound, parameters and kit format may change between versions, without migration. Keep the version you used for projects you care about.*
- Pazo needs no helper of Reza's own to work: `pazo-reza` (offline render, design V125) is not built yet, and Pazo falls back to the Reza Audio Unit for `validate_audio` and renders. It is not part of the package.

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

## 3. Build, sign, notarize, and staple a release `.pkg`

```bash
make build-universal

CODESIGN_IDENTITY="Developer ID Application: Your Name (YOURTEAMID)" \
INSTALLER_SIGN_IDENTITY="Developer ID Installer: Your Name (YOURTEAMID)" \
NOTARY_KEYCHAIN_PROFILE="valongo-notary" \
bash tools/package-trado-macos-pkg.sh build-universal Release dist \
  --name Trado-Casal-macOS-beta8 \
  --require-universal \
  --notarize
```

The script automatically:
- Signs all bundles and helpers with `--options runtime --timestamp` and verifies with `codesign --verify --deep --strict`.
- Signs the `.pkg` with `Developer ID Installer` and verifies with `pkgutil --check-signature`.
- Submits to Apple Notary Service (`xcrun notarytool submit --wait`), prints the Apple log on failure, staples the ticket (`xcrun stapler staple`), validates (`xcrun stapler validate`), and checks Gatekeeper (`spctl -a -vv -t install`).
- Writes `dist/Trado-Casal-macOS-beta8.pkg.sha256`.

## 4. Automated GitHub Actions Release Workflow

`.github/workflows/release-macos-pkg.yml` builds, tests (`ctest`, `pluginval`, `auval`), signs, notarizes, verifies, and attaches `Trado-Casal-macOS-<version>.pkg` + `.sha256` to a **Draft GitHub Release**.

- **Triggers:** pushing a `v*` tag (e.g. `v1.0.0-beta.2`) or manual `workflow_dispatch`. It never runs on pull requests.
- **Reza:** the workflow does not pass `--reza-build`, so a package it builds has no Reza (it is the one it always was). The Reza `.pkg` is built locally for now (EXP-5).
- **Safety:** the job runs inside the `release` GitHub Environment (configure **Required reviewers** on that environment so secrets cannot be accessed without maintainer approval) and refuses to overwrite an already-published release.

### Required secrets in the `release` GitHub Environment

| Secret | Value |
| --- | --- |
| `MACOS_CERT_APP_P12_BASE64` | Base64 of `developerID_application.p12` (key + cert + Apple Developer ID G2 CA) |
| `MACOS_CERT_APP_PASSWORD` | Password used when exporting `developerID_application.p12` |
| `MACOS_CERT_INSTALLER_P12_BASE64` | Base64 of `developerID_installer.p12` (key + cert + Apple Developer ID G2 CA) |
| `MACOS_CERT_INSTALLER_PASSWORD` | Password used when exporting `developerID_installer.p12` |
| `APPLE_NOTARY_KEY_P8_BASE64` | Base64 of App Store Connect API Key (`AuthKey_<KEY_ID>.p8`) |
| `APPLE_NOTARY_KEY_ID` | 10-character App Store Connect Key ID |
| `APPLE_NOTARY_ISSUER_ID` | App Store Connect Issuer UUID |

Optional environment variables (`CODESIGN_IDENTITY`, `INSTALLER_SIGN_IDENTITY`) are auto-detected from the imported `.p12` certificates in the ephemeral keychain.

### Exporting macOS-compatible `.p12` files

Use macOS `/usr/bin/openssl` (LibreSSL) so `security import` on `macos-15` accepts the PKCS#12 cipher, and include Apple's `DeveloperIDG2CA.cer` in the chain:

```bash
/usr/bin/openssl x509 -inform DER -in developerID_application.cer -out /tmp/app.pem
/usr/bin/openssl x509 -inform DER -in DeveloperIDG2CA.cer -out /tmp/g2ca.pem
/usr/bin/openssl pkcs12 -export \
  -inkey developerID_application.key -in /tmp/app.pem -certfile /tmp/g2ca.pem \
  -out developerID_application.p12
```

Repeat for `developerID_installer.{key,cer}`, then upload the base64 secrets into the `release` environment (for example with `gh secret set --env release`).
