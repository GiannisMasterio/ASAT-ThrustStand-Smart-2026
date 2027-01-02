param(
    [Parameter(Mandatory=$true)]
    [string]$Version
)

$ErrorActionPreference = "Stop"

# --- ΡΥΘΜΙΣΕΙΣ (άλλαξε μόνο αν κάποιο path είναι διαφορετικό) ---
$ConstantsFile = "Header\Constants.h"
$SolutionFile  = "QtWidgetsApplication1.sln"
$ExePath       = "x64\Release\ThrustStandGUI.exe"
# ---------------------------------------------------------------

$Version = $Version.TrimStart('v')
$Tag = "v$Version"

Write-Host "`n[1/5] Updating $ConstantsFile to version $Version..." -ForegroundColor Cyan
$content = Get-Content $ConstantsFile -Raw
$newContent = $content -replace '(VERSION\s*=\s*")[^"]+(")', "`${1}$Version`${2}"
Set-Content $ConstantsFile $newContent -NoNewline

Write-Host "[2/5] Finding MSBuild and building Release | x64..." -ForegroundColor Cyan
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) { throw "MSBuild not found!" }

& $msbuild $SolutionFile /p:Configuration=Release /p:Platform=x64 /m /v:minimal
if ($LASTEXITCODE -ne 0) { throw "Build failed!" }

if (-not (Test-Path $ExePath)) {
    throw "Executable not found at '$ExePath'. Check the path at the top of release.ps1."
}

Write-Host "[3/5] Committing and pushing to GitHub..." -ForegroundColor Cyan
git add $ConstantsFile
git commit -m "Release $Tag"
git push

Write-Host "[4/5] Creating and publishing GitHub Release $Tag..." -ForegroundColor Cyan
gh release create $Tag $ExePath --title "$Tag" --notes "Update to version $Tag" --latest

Write-Host "`n[5/5] Done! Release $Tag is live." -ForegroundColor Green
