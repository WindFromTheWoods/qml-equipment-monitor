[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string] $BinaryPath,

    [Parameter(Mandatory = $true)]
    [string] $OutputDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $BinaryPath -PathType Leaf)) {
    throw "Application binary not found: $BinaryPath"
}

New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$destination = Join-Path $OutputDirectory 'equipment-monitor.exe'
Copy-Item -LiteralPath $BinaryPath -Destination $destination -Force
Copy-Item -LiteralPath 'LICENSE' -Destination $OutputDirectory -Force

$deploy = (Get-Command windeployqt -ErrorAction Stop).Source
& $deploy --release --no-translations --qmldir 'src/presentation/qml' --dir $OutputDirectory $destination

if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE"
}

# Check essential runtime components. This does not replace a launch test.
$requiredFiles = @(
    'equipment-monitor.exe',
    'Qt6Core.dll',
    'Qt6Quick.dll',
    'Qt6Sql.dll',
    'platforms/qwindows.dll',
    'sqldrivers/qsqlite.dll'
)
foreach ($relativePath in $requiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $OutputDirectory $relativePath) -PathType Leaf)) {
        throw "Missing runtime component: $relativePath"
    }
}

Write-Host "Windows runtime package created: $OutputDirectory"
