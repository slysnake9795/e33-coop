# Zips the co-op logs of the last day (and any crash file) to the Desktop. Same tool on both PCs, also while the game runs.
# The zip holds the player's Steam name and ID: never post it publicly.
param([string]$Win64 = "", [int]$Hours = 24, [string]$OutDir = "")
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "common.ps1")
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Write-Host "STOP: Expedition 33 was not found on this PC." -ForegroundColor Red; exit 1 }
if (-not $OutDir) { $OutDir = [Environment]::GetFolderPath("Desktop") }
$since = (Get-Date).AddHours(-$Hours)
$ue = Join-Path $Win64 "ue4ss"
$logs = Join-Path $ue "Mods/E33Coop/logs"
$take = @()
if (Test-Path $logs) { $take += @(Get-ChildItem $logs -Directory | Where-Object { Get-ChildItem $_.FullName -Recurse -File | Where-Object { $_.LastWriteTime -gt $since } }) }
$take += @(Get-ChildItem $ue -File | Where-Object { ($_.Name -like "crash_*.dmp" -or $_.Name -like "UE4SS*.log") -and $_.LastWriteTime -gt $since })
$own = Join-Path $env:LOCALAPPDATA "Sandfall\Saved\Crashes"   # a crash at startup is only reported here
if (Test-Path $own) { $take += @(Get-ChildItem $own -Directory | Where-Object { $_.LastWriteTime -gt $since }) }
if (-not $take) { Write-Host "STOP: no co-op logs from the last $Hours hours." -ForegroundColor Red; exit 1 }
$stage = Join-Path ([IO.Path]::GetTempPath()) ("e33logs-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $stage | Out-Null
foreach ($t in $take) { Copy-Item $t.FullName $stage -Recurse -ErrorAction Continue }   # a file that the running game holds is left out
$zip = Join-Path $OutDir ("E33-logs-$([Environment]::MachineName)-" + (Get-Date -Format "yyyyMMdd-HHmmss") + ".zip")
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Remove-Item $stage -Recurse -Force
Write-Host "Done: $zip"
Write-Host "True"
