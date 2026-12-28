# Code signing policy

This policy covers the installers of Trado, Casal, Reza and the Pazo helpers published by Valongo Audio in the [releases of this repository](https://github.com/valongo-audio/trado-casal/releases).

## Current state

| Platform | Installer | Code signature |
| --- | --- | --- |
| macOS | `.pkg` | Signed with a Valongo Audio Apple Developer ID and notarized by Apple |
| Windows x64 | `.exe` | **Not signed** |
| Linux x86_64 | `.tar.gz` | **Not signed** |

Windows may show a Microsoft Defender SmartScreen warning for the unsigned setup. No third party has granted code signing to this project. Valongo Audio intends to apply to the [SignPath Foundation](https://signpath.org/) for free code signing of open-source software; until an application is accepted, the Windows files stay unsigned. This page will change when that changes.

## Where the files come from

- The source code is public: [trado-casal](https://github.com/valongo-audio/trado-casal), [reza](https://github.com/valongo-audio/reza) and [pazo](https://github.com/valongo-audio/pazo).
- The Windows and Linux installers are built on GitHub-hosted runners from that source, by workflows that a maintainer starts by hand: [`windows-plugins.yml`](.github/workflows/windows-plugins.yml) and [`linux-plugins.yml`](.github/workflows/linux-plugins.yml).
- The macOS installer is built, signed and notarized on a Valongo Audio computer with [`tools/release-macos-pkg.sh`](tools/release-macos-pkg.sh). The signing keys are not stored in any repository.
- Every installer carries the Pazo package published in the Pazo releases, checked against its SHA-256 when the installer is built.

## Verifying a download

Each installer is published with a `.sha256` file in the same release. Download installers only from the releases of this repository or from the links on [valongoaudio.com](https://valongoaudio.com/), and compare the checksum before running them:

```sh
shasum -a 256 Trado-Casal-macOS-beta20.pkg                                      # macOS
sha256sum -c Trado-Casal-Linux-x86_64-beta20.tar.gz.sha256                      # Linux
```

```powershell
Get-FileHash -Algorithm SHA256 .\Trado-Casal-Windows-x64-beta20.exe             # Windows
```

A checksum shows that the file is the one published in the release; it is not a code signature.

On macOS you can also check the signature and notarization:

```sh
spctl -a -vv -t install Trado-Casal-macOS-beta20.pkg
```

## Roles

Valongo Audio maintains the project. Only Valongo Audio maintainers merge into the public repositories, start the release builds and publish releases. External contributions arrive as pull requests, require the [Contributor License Agreement](CONTRIBUTING.md) and are reviewed by a maintainer before they are merged.

## Privacy

The plug-ins do not send data over the network. Setting up Pazo, which is optional, downloads `uv`, Python and the Python packages Pazo needs. Pazo works with the AI assistant you choose; if that assistant is a hosted service, its own privacy terms apply to what you send it.

## Reporting a problem

If a download does not match its checksum, or you find a file that claims to come from Valongo Audio and is not in these releases, please open an issue in [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues).
