# Keeps the debug symbols of a Windows release build (M1-33.10): <Name>.pdb.zip and its .sha256.
# The setup never ships them. Fails if the .pdb of any plug-in or helper is missing.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [string]$RezaBuildDir = '',
    [Parameter(Mandatory = $true)][string]$OutDir,
    [Parameter(Mandatory = $true)][string]$Name
)

$ErrorActionPreference = 'Stop'

# Each symbol file and the build tree it is searched in, at any depth.
$search = [ordered]@{
    'Trado.pdb'     = $BuildDir
    'Casal.pdb'     = $BuildDir
    'pazo-link.pdb' = $BuildDir
    'pazo-midi.pdb' = $BuildDir
}
if ($RezaBuildDir) { $search['Reza.pdb'] = $RezaBuildDir }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$work = Join-Path $OutDir "$Name.pdb"
if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
New-Item -ItemType Directory -Force -Path $work | Out-Null

foreach ($file in $search.Keys) {
    $folder = (Resolve-Path -LiteralPath $search[$file]).ProviderPath.TrimEnd('\', '/')
    $found = @(Get-ChildItem -LiteralPath $folder -Recurse -File -Filter $file)
    if ($found.Count -eq 0) { throw "No $file under $folder (build Release with MSVC: CMake adds /Zi and /DEBUG:FULL)." }
    # The linker's .pdb sits with its binary: in the VST3 bundle, or at the top of the tree for a helper. A compiler
    # .pdb of a static library can have the same name (JUCE names the shared code after the plug-in).
    if ($file -like 'pazo-*') {
        $best = @($found | Where-Object { $_.DirectoryName -eq $folder })
    } else {
        $best = @($found | Where-Object { $_.FullName -match '[\\/]VST3[\\/]' })
    }
    if ($best.Count -eq 0) {
        Write-Warning "$file is not next to its binary; taking the largest one under $folder. Check it is the linker's."
        $best = $found
    }
    $chosen = $best | Sort-Object Length -Descending | Select-Object -First 1
    Write-Host "$file from $($chosen.FullName)"
    Copy-Item -LiteralPath $chosen.FullName -Destination $work
}

$zip = Join-Path $OutDir "$Name.pdb.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path (Join-Path $work '*') -DestinationPath $zip
Remove-Item -LiteralPath $work -Recurse -Force
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$zip.sha256", "$hash  $Name.pdb.zip`n")
Write-Host "Debug symbols: $zip"
