# Builds the Windows x64 setup of Valongo Audio (Trado, Casal, Reza, the Pazo helpers, factory content and the
# optional Pazo component) with Inno Setup, plus its .sha256. Unsigned.
#
# On a Windows PC with Visual Studio 2022 (C++), Git and Inno Setup 6.3+, with the Reza checkout next to this one:
#   powershell -ExecutionPolicy Bypass -File tools\package-windows-exe.ps1 -Build
# Without -Build it packages the existing builds (CI does this after its tests).
# Keep it ASCII (Windows PowerShell 5.1).
[CmdletBinding()]
param(
    [string]$BuildDir = 'build-win',
    [string]$RezaRoot = '',        # Reza checkout; default ..\drum-synth, then ..\reza
    [string]$RezaBuildDir = '',    # default <RezaRoot>\build-win
    [string]$OutDir = 'dist',
    [string]$PackageName = '',     # default Trado-Casal-Windows-x64-beta<N>
    [string]$DisplayVersion = '',  # the version the setup shows; default "<version> Beta <N>"
    [string]$PazoWheel = '',       # a local pazo-*.whl to bundle
    [string]$PazoWheelUrl = '',    # default: the URL the macOS package uses
    [string]$PazoWheelSha256 = '', # required with a -PazoWheelUrl other than the default
    [switch]$WithoutReza,
    [switch]$Build,
    [string]$Iscc = '',
    [string]$BinariesManifest = '' # CI: binaries.json of the build job; adds Docs\build-info.json (needs python)
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

function Resolve-UserPath([string]$Path, [string]$Base) {
    if ([IO.Path]::IsPathRooted($Path)) { return [IO.Path]::GetFullPath($Path) }
    return [IO.Path]::GetFullPath((Join-Path $Base $Path))
}

function Assert-Exists([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { throw "Missing required file or build output: $Path" }
}

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit $LASTEXITCODE)" }
}

$BuildDir = Resolve-UserPath $BuildDir $repo
$OutDir = Resolve-UserPath $OutDir $repo
$withReza = -not $WithoutReza

if ($withReza) {
    if (-not $RezaRoot) {
        foreach ($name in 'drum-synth', 'reza') {
            $candidate = Join-Path (Split-Path -Parent $repo) $name
            if (Test-Path (Join-Path $candidate 'CMakeLists.txt')) { $RezaRoot = $candidate; break }
        }
        if (-not $RezaRoot) { throw 'No Reza checkout next to this one. Pass -RezaRoot, or -WithoutReza.' }
    }
    $RezaRoot = Resolve-UserPath $RezaRoot (Get-Location).Path
    Assert-Exists (Join-Path $RezaRoot 'CMakeLists.txt')
    if (-not $RezaBuildDir) { $RezaBuildDir = Join-Path $RezaRoot 'build-win' }
    $RezaBuildDir = Resolve-UserPath $RezaBuildDir (Get-Location).Path
}

if ($Build) {
    . (Join-Path $PSScriptRoot 'win-installer\enter-vs-env.ps1')
    # Name the compiler: CMake with Ninja would otherwise pick a MinGW gcc found on PATH.
    $configure = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DVALONGO_COPY_PLUGINS=OFF',
        '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl')
    Invoke-Checked cmake (@('-S', $repo, '-B', $BuildDir) + $configure)
    Invoke-Checked cmake @('--build', $BuildDir, '--target', 'Trado_VST3', 'Casal_VST3', 'pazo_link', 'pazo_midi')
    if ($withReza) {
        Invoke-Checked cmake (@('-S', $RezaRoot, '-B', $RezaBuildDir) + $configure)
        Invoke-Checked cmake @('--build', $RezaBuildDir, '--target', 'Reza_VST3', 'reza_factory_kits_install')
    }
}

$cmakeText = Get-Content -Raw -LiteralPath (Join-Path $repo 'CMakeLists.txt')
if ($cmakeText -notmatch 'project\s*\(\s*Trado\s+VERSION\s+([0-9]+(?:\.[0-9]+)*)') { throw 'No version in CMakeLists.txt' }
$version = $Matches[1]
# What this release is made of: its version and the published Pazo wheel every installer carries.
$suite = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'suite-release.env') | ConvertFrom-StringData
$beta = $suite.SUITE_VERSION -replace '^.*beta\.', ''
if (-not $PackageName) { $PackageName = "Trado-Casal-Windows-x64-beta$beta" }
if ($PackageName -notmatch '^[A-Za-z0-9._-]+$') { throw "Unsafe package name: $PackageName" }
if (-not $DisplayVersion) { $DisplayVersion = "$version Beta $beta" }
if ($DisplayVersion -notmatch '^[A-Za-z0-9 ._()-]+$') { throw "Unsafe display version: $DisplayVersion" }

$vst3 = [ordered]@{
    'Trado' = Join-Path $BuildDir 'Trado_artefacts\Release\VST3\Trado.vst3'
    'Casal' = Join-Path $BuildDir 'casal\Casal_artefacts\Release\VST3\Casal.vst3'
}
if ($withReza) { $vst3['Reza'] = Join-Path $RezaBuildDir 'Reza_artefacts\Release\VST3\Reza.vst3' }
$helpers = @((Join-Path $BuildDir 'pazo-link.exe'), (Join-Path $BuildDir 'pazo-midi.exe'))
foreach ($path in @($vst3.Values) + $helpers) { Assert-Exists $path }

# --- Stage -------------------------------------------------------------------
$stage = Join-Path $BuildDir 'installer-stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
$data = Join-Path $stage 'data'

function New-Folder([string]$Path) {
    New-Item -ItemType Directory -Force -Path $Path | Out-Null
    return $Path
}

$null = New-Folder (Join-Path $stage 'vst3')
foreach ($name in $vst3.Keys) {
    Copy-Item -LiteralPath $vst3[$name] -Destination (Join-Path $stage "vst3\$name.vst3") -Recurse
}
# Debug symbols and linker leftovers are never shipped (tools/win-installer/archive_pdbs.py keeps the .pdb files).
Get-ChildItem -LiteralPath (Join-Path $stage 'vst3') -Recurse -File |
    Where-Object { '.pdb', '.ilk', '.lib', '.exp' -contains $_.Extension } |
    Remove-Item -Force
foreach ($name in $vst3.Keys) { Assert-Exists (Join-Path $stage "vst3\$name.vst3\Contents\x86_64-win\$name.vst3") }

$bin = New-Folder (Join-Path $data 'bin')
foreach ($helper in $helpers) { Copy-Item -LiteralPath $helper -Destination $bin }

# Copies the files matching a filter, keeping their subfolders. Returns how many there were.
function Copy-Tree([string]$Source, [string]$Destination, [string]$Filter) {
    Assert-Exists $Source
    $root = (Resolve-Path -LiteralPath $Source).Path.TrimEnd('\', '/')
    $files = @(Get-ChildItem -LiteralPath $root -Recurse -File -Filter $Filter | Where-Object { $_.Name -ne '.DS_Store' })
    foreach ($file in $files) {
        $target = Join-Path $Destination $file.FullName.Substring($root.Length + 1)
        $null = New-Folder (Split-Path -Parent $target)
        Copy-Item -LiteralPath $file.FullName -Destination $target
    }
    if ($files.Count -eq 0) { throw "No $Filter files in $Source" }
    return $files.Count
}

$null = Copy-Tree (Join-Path $repo 'styles') (Join-Path $data 'Trado\Styles') '*.json'
$null = Copy-Tree (Join-Path $repo 'casal\data\styles') (Join-Path $data 'Casal\Styles') '*.json'
$null = Copy-Tree (Join-Path $repo 'casal\presets\vital') (Join-Path $data 'Casal\Presets\Vital') '*'
$null = Copy-Tree (Join-Path $repo 'casal\presets\surge') (Join-Path $data 'Casal\Presets\Surge XT') '*'

$docs = New-Folder (Join-Path $data 'Docs')
foreach ($doc in 'LICENSE', 'NOTICE.md', 'TRADEMARK.md', 'docs\QUICKSTART-TRADO.md') {
    Copy-Item -LiteralPath (Join-Path $repo $doc) -Destination $docs
}

if ($withReza) {
    $kitsTool = Join-Path $RezaBuildDir 'reza_factory_kits_install.exe'
    Assert-Exists $kitsTool
    $kits = New-Folder (Join-Path $data 'Reza\Factory\Kits')
    # The plug-in's own writer, so the files are byte for byte what Reza would write itself.
    & $kitsTool $kits | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$kitsTool failed (exit $LASTEXITCODE)" }
    $expected = @(Get-ChildItem -LiteralPath (Join-Path $RezaRoot 'library\kits') -Recurse -File -Filter '*.rezakit').Count
    $written = @(Get-ChildItem -LiteralPath $kits -Recurse -File -Filter '*.rezakit').Count
    if ($written -lt 1 -or $written -ne $expected) {
        throw "$kitsTool wrote $written kits but library\kits has $expected (build the tool from the same Reza commit)."
    }
    $voices = Copy-Tree (Join-Path $RezaRoot 'library\voices') (Join-Path $data 'Reza\Factory\Voices') '*.rezavoice'
    $rezaDocs = New-Folder (Join-Path $data 'Docs-Reza')
    foreach ($doc in 'LICENSE', 'NOTICE.md', 'library\roms\LICENSE-CC0') {
        Copy-Item -LiteralPath (Join-Path $RezaRoot $doc) -Destination $rezaDocs
    }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'win-installer\copy-reza-content.ps1') -Destination $data
    Write-Host "Reza: $written factory kits, $voices factory voices."
}

$pazo = New-Folder (Join-Path $data 'pazo')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'win-installer\install-pazo.ps1') -Destination $pazo
if ($PazoWheel -and $PazoWheelUrl) { throw 'Pass -PazoWheel or -PazoWheelUrl, not both.' }
if ($PazoWheel) {
    $PazoWheel = Resolve-UserPath $PazoWheel (Get-Location).Path
    Assert-Exists $PazoWheel
    if ((Split-Path -Leaf $PazoWheel) -notlike 'pazo-*.whl') { throw "The wheel must be named pazo-*.whl: $PazoWheel" }
    Copy-Item -LiteralPath $PazoWheel -Destination $pazo
    Write-Host "Bundling Pazo wheel: $(Split-Path -Leaf $PazoWheel)"
} else {
    # Every setup carries Pazo: the wheel is downloaded and verified now, not when the user installs.
    $defaultUrl = $suite.SUITE_PAZO_WHEEL_URL
    $defaultSha = $suite.SUITE_PAZO_WHEEL_SHA256
    if (-not $PazoWheelUrl) { $PazoWheelUrl = $defaultUrl }
    if (-not $PazoWheelSha256 -and $PazoWheelUrl -eq $defaultUrl) { $PazoWheelSha256 = $defaultSha }
    if (-not $PazoWheelSha256) { throw "Pass -PazoWheelSha256 with the SHA-256 of $PazoWheelUrl" }
    if (-not $PazoWheelUrl.StartsWith('https://')) { throw "The Pazo wheel URL must be https: $PazoWheelUrl" }
    $wheelFile = Join-Path $pazo (Split-Path -Leaf ([Uri]$PazoWheelUrl).AbsolutePath)
    if ((Split-Path -Leaf $wheelFile) -notlike 'pazo-*.whl') { throw "The URL must end in pazo-*.whl: $PazoWheelUrl" }
    Invoke-WebRequest -UseBasicParsing -Uri $PazoWheelUrl -OutFile $wheelFile
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $wheelFile).Hash
    if ($actual -ne $PazoWheelSha256.Trim()) { throw "Pazo wheel SHA-256 mismatch: expected $PazoWheelSha256, got $actual" }
    Write-Host "Bundling the verified Pazo wheel from $PazoWheelUrl"
}

# Which run compiled these binaries, and which wheel the setup carries (E88.2).
if ($BinariesManifest) {
    $BinariesManifest = Resolve-UserPath $BinariesManifest (Get-Location).Path
    Assert-Exists $BinariesManifest
    $wheels = @(Get-ChildItem -LiteralPath $pazo -File -Filter 'pazo-*.whl')
    if ($wheels.Count -ne 1) { throw "Expected one Pazo wheel in $pazo" }
    $buildInfo = Join-Path $docs 'build-info.json'
    Invoke-Checked python @('-I', (Join-Path $PSScriptRoot 'ci_binaries.py'), 'build-info',
        '--manifest', $BinariesManifest, '--wheel', $wheels[0].FullName, '--package', $PackageName, '--out', $buildInfo)
}

# --- Setup -------------------------------------------------------------------
if (-not $Iscc) {
    $command = Get-Command iscc.exe -ErrorAction SilentlyContinue
    if ($command) { $Iscc = $command.Source }
    foreach ($root in ${env:ProgramFiles(x86)}, $env:ProgramFiles, (Join-Path "$env:LOCALAPPDATA" 'Programs')) {
        if (-not $Iscc -and $root) {
            $candidate = Join-Path $root 'Inno Setup 6\ISCC.exe'
            if (Test-Path -LiteralPath $candidate) { $Iscc = $candidate }
        }
    }
}
if (-not $Iscc) { throw 'Inno Setup 6.3 or later (ISCC.exe) is required: https://jrsoftware.org/isdl.php' }

$null = New-Folder $OutDir
$defines = @("/DStageDir=$stage", "/DAppVersion=$version", "/DDisplayVersion=$DisplayVersion", "/DOutputDir=$OutDir", "/DPackageName=$PackageName")
if ($withReza) { $defines += '/DWithReza' }
Invoke-Checked $Iscc ($defines + (Join-Path $PSScriptRoot 'win-installer\valongo-suite.iss'))

$setup = Join-Path $OutDir "$PackageName.exe"
Assert-Exists $setup
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $setup).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$setup.sha256", "$hash  $PackageName.exe`n")
if ($BinariesManifest) { Copy-Item -LiteralPath $buildInfo -Destination (Join-Path $OutDir "$PackageName.build-info.json") }

Write-Host ''
Write-Host "WARNING: $setup is UNSIGNED; Windows SmartScreen will warn about it."
Write-Host "Packaged: $setup"
Write-Host "SHA-256:  $hash"
