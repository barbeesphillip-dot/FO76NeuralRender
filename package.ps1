# Builds the zip that Fallout 76 Quick Configuration installs as "Loose files".
# Usage: ./package.ps1 -BuildDir build\Release [-SlSdkDir <Streamline SDK root>]
param(
  [Parameter(Mandatory)] [string] $BuildDir,
  [string] $SlSdkDir = "",
  [string] $Version = "0.1.0"
)
$ErrorActionPreference = "Stop"
$stage = Join-Path $PSScriptRoot "dist\stage"
Remove-Item -Recurse -Force (Join-Path $PSScriptRoot "dist") -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force (Join-Path $stage "FO76NeuralRender\logs") | Out-Null

# Root of the game folder: only d3d11.dll (dxgi.dll is never touched).
Copy-Item (Join-Path $BuildDir "d3d11.dll") $stage
Copy-Item (Join-Path $PSScriptRoot "package\FO76NeuralRender\*") (Join-Path $stage "FO76NeuralRender") -Recurse
New-Item -ItemType File (Join-Path $stage "FO76NeuralRender\logs\.keep") | Out-Null

if ($SlSdkDir) {
  # Production (non-debug, non-development) runtime DLLs from the Streamline SDK.
  $wanted = @("sl.interposer.dll", "sl.common.dll", "sl.dlss.dll", "nvngx_dlss.dll")
  $all = Get-ChildItem $SlSdkDir -Recurse -Filter *.dll |
         Where-Object { $_.FullName -notmatch "(?i)\\(development|debug)\\" }
  foreach ($n in $wanted) {
    $f = $all | Where-Object Name -eq $n | Select-Object -First 1
    if (-not $f) { throw "Streamline file $n not found under $SlSdkDir" }
    Copy-Item $f.FullName (Join-Path $stage "FO76NeuralRender")
  }
  # DLSS 5 neural-rendering plugin, if this SDK release ships it.
  $all | Where-Object { $_.Name -match "(?i)^(sl\.dlss_nr|nvngx_dlss_?nr).*\.dll$" } |
    ForEach-Object { Copy-Item $_.FullName (Join-Path $stage "FO76NeuralRender") }
}

$zip = Join-Path $PSScriptRoot "dist\FO76NeuralRender-$Version.zip"
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Write-Host "Created $zip"
Get-ChildItem $stage -Recurse -File | ForEach-Object { Write-Host "  " $_.FullName.Substring($stage.Length + 1) }
