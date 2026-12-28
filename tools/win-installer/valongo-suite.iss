; Valongo Audio for Windows x64: Trado, Casal and Reza (VST3), the Pazo helpers, factory content and, optionally, Pazo.
; Built by tools/package-windows-exe.ps1, which stages the files and passes the defines below. Inno Setup 6.3 or later.
; Unsigned for now. SignPath signs the plug-ins and helpers before packaging and the finished setup after it (see
; .github/workflows/windows-plugins.yml).

#ifndef StageDir
  #error Run tools/package-windows-exe.ps1: it defines StageDir, AppVersion, DisplayVersion, OutputDir, PackageName and WithReza
#endif
#ifndef DisplayVersion
  #define DisplayVersion AppVersion + " Beta"
#endif

[Setup]
; Never change AppId: upgrades and uninstalling find the installed suite by it.
AppId={{6E0349BB-2BD4-4626-AC9F-5EEE2EC52662}
AppName=Valongo Audio
AppVersion={#AppVersion}
AppVerName=Valongo Audio {#DisplayVersion}
AppPublisher=Valongo Audio
AppPublisherURL=https://valongoaudio.com
VersionInfoVersion={#AppVersion}
DefaultDirName={commonappdata}\Valongo Audio
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile={#StageDir}\data\Docs\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename={#PackageName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Valongo Audio
CloseApplications=yes
; Inno Setup 6.7 turns RedirectionGuard on by default, and the programs in [Run] inherit it: uv then cannot follow the
; link it creates for its own Python (os error 448). runasoriginaluser does not avoid it if the setup was started as
; administrator.
#if Ver >= 0x06070000
RedirectionGuard=no
#endif

[Types]
Name: "standard"; Description: "Full suite: instruments and Pazo"
Name: "custom"; Description: "Custom: untick what you do not want"; Flags: iscustom

[Components]
Name: "trado"; Description: "Trado (VST3)"; Types: standard custom
Name: "casal"; Description: "Casal (VST3)"; Types: standard custom
#ifdef WithReza
Name: "reza"; Description: "Reza (VST3), factory kits and voices"; Types: standard custom
#endif
Name: "pazo"; Description: "Pazo AI Orchestrator (optional; needs an internet connection)"; Types: standard custom

[InstallDelete]
; Factory content belongs to the installer: an upgrade must not keep files that a newer version dropped.
Type: filesandordirs; Name: "{app}\Trado\Styles"
Type: filesandordirs; Name: "{app}\Casal\Styles"
Type: filesandordirs; Name: "{app}\Casal\Presets"
Type: filesandordirs; Name: "{app}\Reza\Factory"
Type: filesandordirs; Name: "{app}\pazo"

[Files]
Source: "{#StageDir}\vst3\Trado.vst3\*"; DestDir: "{commoncf64}\VST3\Trado.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: trado
Source: "{#StageDir}\vst3\Casal.vst3\*"; DestDir: "{commoncf64}\VST3\Casal.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: casal
Source: "{#StageDir}\data\bin\*"; DestDir: "{app}\bin"; Flags: ignoreversion
Source: "{#StageDir}\data\Docs\*"; DestDir: "{app}\Docs"; Flags: ignoreversion
Source: "{#StageDir}\data\Trado\*"; DestDir: "{app}\Trado"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: trado
Source: "{#StageDir}\data\Casal\*"; DestDir: "{app}\Casal"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: casal
#ifdef WithReza
Source: "{#StageDir}\vst3\Reza.vst3\*"; DestDir: "{commoncf64}\VST3\Reza.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: reza
Source: "{#StageDir}\data\Reza\*"; DestDir: "{app}\Reza"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: reza
Source: "{#StageDir}\data\Docs-Reza\*"; DestDir: "{app}\Docs\Reza"; Flags: ignoreversion; Components: reza
Source: "{#StageDir}\data\copy-reza-content.ps1"; DestDir: "{app}"; Flags: ignoreversion; Components: reza
#endif
Source: "{#StageDir}\data\pazo\*"; DestDir: "{app}\pazo"; Flags: ignoreversion; Components: pazo

[Run]
; Both run as the person who started the setup, not as the administrator: they write to that user's folders.
#ifdef WithReza
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\copy-reza-content.ps1"""; StatusMsg: "Copying Reza's factory kits and voices..."; Flags: runasoriginaluser runhidden waituntilterminated; Components: reza
#endif
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\pazo\install-pazo.ps1"" -FromInstaller"; StatusMsg: "Setting up Pazo (downloading; this can take a few minutes)..."; Flags: runasoriginaluser waituntilterminated; Components: pazo

; Uninstalling removes what was installed above. %APPDATA%\Valongo Audio (songs, styles, kits, voices, settings, and
; the factory copies of Reza) is the user's and stays. Pazo itself belongs to the user's uv: "pazo setup --uninstall"
; and then "uv tool uninstall pazo" remove it.
