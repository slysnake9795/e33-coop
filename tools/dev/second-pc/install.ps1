# Installs the packed co-op build on the second PC (started by Install.cmd). Never creates remotetest.txt.
# An older dwmapi.dll / ue4ss folder is moved to Win64\e33coop-backup-<date>, the player's saves are only copied.
param([string]$Win64 = "")
$ErrorActionPreference = "Stop"
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
. (Join-Path $PSScriptRoot "common.ps1")

if (Get-Process "SandFall-Win64-Shipping" -ErrorAction SilentlyContinue) { Stop-Here "close the game first." }
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Stop-Here "Expedition 33 was not found. Install it from Steam on this PC and start it once." }
$src = Join-Path $PSScriptRoot "game"
$files = foreach ($l in Get-Content (Join-Path $PSScriptRoot "files.txt")) { if ($l -match '^([0-9A-F]{64})  (.+)$') { [pscustomobject]@{ hash = $Matches[1]; path = $Matches[2] } } }
function Get-Wrong([string]$root) { @($files | Where-Object { $p = Join-Path $root $_.path; -not (Test-Path $p) -or (Get-FileHash $p).Hash -ne $_.hash } | ForEach-Object { $_.path }) }
$bad = Get-Wrong $src
if (-not $files -or $bad) { Stop-Here "the zip was not fully extracted. Extract it again. ($($bad -join ', '))" }

Backup-Saves
$mod = Join-Path $Win64 "ue4ss/Mods/E33Coop"
$ini = Join-Path $mod "settings.ini"
$oldSettings = $(if (Test-Path $ini) { [IO.File]::ReadAllText($ini) } else { $null })
$old = @("dwmapi.dll", "ue4ss" | ForEach-Object { Join-Path $Win64 $_ } | Where-Object { Test-Path $_ })
if ($old) {
    $bak = Join-Path $Win64 ("e33coop-backup-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
    New-Item -ItemType Directory $bak | Out-Null
    foreach ($o in $old) { Move-Item $o $bak }
    Write-Host "The files of an earlier mod install were moved to $bak"
}
foreach ($n in "dwmapi.dll", "ue4ss") { Copy-Item (Join-Path $src $n) $Win64 -Recurse -Force }
$installed = Get-Wrong $Win64 | Where-Object { $_ -ne "build-info.txt" }
if ($installed) { Stop-Here "these files are missing or changed, often because of an antivirus: $($installed -join ', ')" }
if ($oldSettings) { [IO.File]::WriteAllText($ini, $oldSettings, (New-Object System.Text.UTF8Encoding $false)) }
Set-UpdatesOff $ini

$ok = (Test-UpdatesOff $ini) -and -not (Test-Path (Join-Path $mod "remotetest.txt"))
Write-Host "Installed in $Win64"
Write-Host "Auto-update off: $(Test-UpdatesOff $ini)"
$paks = @(Get-PakMods $Win64)
if ($paks) { $ok = $false; Write-Host "PROBLEM: this PC has other mods, remove them or the two games may refuse to connect: $($paks -join ', ')" -ForegroundColor Yellow }
$want = (Get-Content (Join-Path $PSScriptRoot "game-build.txt") -Raw); $have = Get-GameBuild $Win64
if ($want -and $have -and "$want".Trim() -ne $have) { $ok = $false; Write-Host "PROBLEM: the game's version is $have here and $("$want".Trim()) on the other PC. Update the game in Steam on both PCs." -ForegroundColor Yellow }
elseif (-not $want -or -not $have) { Write-Host "The game's version could not be compared. The mod checks it again when you connect." }
else { Write-Host "Same game version as the other PC: True" }
Write-Host $ok
