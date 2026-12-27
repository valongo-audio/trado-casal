# Install uv (if missing), install Pazo with MCP support via uv, and run `pazo setup`.
# Run by the Windows installer as the desktop user, and safe to run again by hand:
#   powershell -ExecutionPolicy Bypass -File "C:\ProgramData\Valongo Audio\pazo\install-pazo.ps1"
# Windows PowerShell 5.1 compatible; keep it ASCII (5.1 reads a file without a BOM in the ANSI code page).
[CmdletBinding()]
param(
    [string]$Wheel = $env:PAZO_WHEEL_SOURCE,  # a local .whl or an https:// URL
    [switch]$DryRun,                          # preview `pazo setup` without changing client configs
    [switch]$FromInstaller                    # internal: on failure, open a note for the user
)

$ErrorActionPreference = 'Stop'

$logDir = Join-Path $env:APPDATA 'Valongo Audio\Pazo\Logs'
$logFile = Join-Path $logDir 'install.log'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$retry = "powershell -ExecutionPolicy Bypass -File `"$PSCommandPath`""

function Write-Log([string]$Message) {
    Write-Host $Message
    Add-Content -LiteralPath $logFile -Value $Message -Encoding UTF8
}

# Runs a program, copies what it prints to the log, and returns its exit code.
function Invoke-Logged([string]$Program, [string[]]$Arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'  # 5.1 turns a program's stderr into a terminating error otherwise
    try {
        & $Program @Arguments 2>&1 | ForEach-Object { Write-Log "$_" }
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previous
    }
}

function Find-Uv {
    $command = Get-Command uv.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    foreach ($candidate in @(
            (Join-Path $env:USERPROFILE '.local\bin\uv.exe'),
            (Join-Path $env:USERPROFILE '.cargo\bin\uv.exe'),
            (Join-Path $env:LOCALAPPDATA 'Programs\uv\uv.exe'))) {
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    return $null
}

function Get-WheelSource {
    if ($Wheel) { return $Wheel }
    $bundled = Get-ChildItem -LiteralPath $PSScriptRoot -Filter 'pazo-*.whl' | Sort-Object Name | Select-Object -Last 1
    if ($bundled) { return $bundled.FullName }
    $urlFile = Join-Path $PSScriptRoot 'pazo-wheel-url.txt'
    if (Test-Path -LiteralPath $urlFile) {
        $url = Get-Content -LiteralPath $urlFile | Where-Object { $_ -notmatch '^\s*(#|$)' } | Select-Object -First 1
        if ($url) { return $url.Trim() }
    }
    throw "No Pazo wheel (.whl) or pazo-wheel-url.txt found in $PSScriptRoot"
}

function Install-Pazo {
    $uv = Find-Uv
    if (-not $uv) {
        $installerUrl = 'https://astral.sh/uv/install.ps1'
        if ($env:PAZO_UV_INSTALLER_URL) { $installerUrl = $env:PAZO_UV_INSTALLER_URL }
        if (-not $installerUrl.StartsWith('https://')) { throw "The uv installer URL must be https: $installerUrl" }
        Write-Log "uv not found; downloading the official uv installer from $installerUrl ..."
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $installer = Join-Path $env:TEMP ('uv-install-' + [Guid]::NewGuid().ToString('N') + '.ps1')
        try {
            Invoke-WebRequest -UseBasicParsing -Uri $installerUrl -OutFile $installer -TimeoutSec 120
            $code = Invoke-Logged 'powershell.exe' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $installer)
            if ($code -ne 0) { throw "The uv installer failed (exit $code)." }
        } finally {
            Remove-Item -LiteralPath $installer -ErrorAction SilentlyContinue
        }
        $uv = Find-Uv
        if (-not $uv) { throw 'uv was installed, but uv.exe could not be located.' }
    }
    Write-Log "Using uv: $uv"

    $source = Get-WheelSource
    $isLocal = Test-Path -LiteralPath $source
    if ($isLocal) {
        # A file URI keeps spaces in the path (user names, "Valongo Audio") out of the PEP 508 reference.
        $spec = 'pazo[mcp] @ ' + [Uri]::new((Resolve-Path -LiteralPath $source).ProviderPath, [UriKind]::Absolute).AbsoluteUri
        Write-Log "Installing Pazo from the wheel $(Split-Path -Leaf $source)"
    } else {
        $spec = "pazo[mcp] @ $source"
        Write-Log "Installing Pazo from URL: $source"
    }

    $installArgs = @('tool', 'install', '--force', '--no-build', '--reinstall-package', 'pazo', '--python', '3.12')
    if ($FromInstaller) { $installArgs += '--no-progress' }
    if (-not $env:UV_HTTP_TIMEOUT) { $env:UV_HTTP_TIMEOUT = '30' }
    $code = Invoke-Logged $uv ($installArgs + $spec)
    if ($code -ne 0 -and $isLocal) {
        Write-Log 'Online install failed; trying an offline install from the local cache...'
        $code = Invoke-Logged $uv ($installArgs + '--offline' + $spec)
    }
    if ($code -ne 0) { throw "uv tool install failed (exit $code). The first install needs an internet connection." }

    # Adds uv's tool folder to the user's PATH for new terminals.
    Invoke-Logged $uv @('tool', 'update-shell') | Out-Null

    $binDir = (& $uv tool dir --bin | Select-Object -First 1)
    $pazo = Join-Path $binDir 'pazo.exe'
    if (-not (Test-Path -LiteralPath $pazo)) { throw "Pazo was installed by uv, but $pazo is missing." }

    $setupArgs = @('setup')
    if ($DryRun) { $setupArgs += '--dry-run' }
    $env:PYTHONUTF8 = '1'  # the output goes through a pipe, where Python would use the ANSI code page
    Write-Log "Running: $pazo $($setupArgs -join ' ')"
    $code = Invoke-Logged $pazo $setupArgs
    if ($code -ne 0) { throw "pazo setup failed (exit $code)." }
}

[Console]::OutputEncoding = [Text.Encoding]::UTF8
Write-Log ''
Write-Log "=== Pazo Windows setup started: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss zzz') (user=$env:USERNAME) ==="
try {
    Install-Pazo
    Write-Log 'Pazo installation and setup completed successfully.'
    exit 0
} catch {
    Write-Log "Error: $($_.Exception.Message)"
    Write-Log 'The plug-ins are installed and work without Pazo. Once online, run:'
    Write-Log "  $retry"
    if ($FromInstaller) { Start-Process notepad.exe -ArgumentList "`"$logFile`"" }
    exit 1
}
