# Copies Reza's factory kits and voices to the user's folder, where Reza and Pazo look for them.
# Run by the Windows installer as the desktop user. Only files under the two Factory folders are written, and nothing
# is deleted: the user's own kits and voices are never touched. Keep it ASCII (Windows PowerShell 5.1).
[CmdletBinding()]
param([string]$Source = (Join-Path $PSScriptRoot 'Reza\Factory'))

$ErrorActionPreference = 'Stop'
foreach ($kind in 'Kits', 'Voices') {
    $from = Join-Path $Source $kind
    if (-not (Test-Path -LiteralPath $from)) { continue }
    $to = Join-Path $env:APPDATA "Valongo Audio\Reza\$kind\Factory"
    New-Item -ItemType Directory -Force -Path $to | Out-Null
    Copy-Item -Path (Join-Path $from '*') -Destination $to -Recurse -Force
}
