# Packs the installed co-op build into one zip for the second PC. Run on the first PC, game closed.
#   powershell -ExecutionPolicy Bypass -File pack.ps1 -Build "...\build-38" -Commit cd3b9a9...
# Checks first that the build, release\game and the game folder hold the same files, then adds the installer.
# Never packs logs, crash files or remotetest.txt. Turns the mod's auto-update off here and in the zip: without
# settings.ini the mod's default is "auto", which would install the original developer's version over this one.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Commit,
    [string]$Release = "$PSScriptRoot\..\release\game",
    [string]$Win64 = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Binaries\Win64",
    [string]$Out = "$PSScriptRoot\E33-Coop-second-PC.zip"
)
$ErrorActionPreference = "Stop"
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
. (Join-Path $PSScriptRoot "common.ps1")

if (Get-Process "SandFall-Win64-Shipping" -ErrorAction SilentlyContinue) { Stop-Here "close the game first." }
foreach ($d in $Build, $Release, $Win64) { if (-not (Test-Path $d)) { Stop-Here "folder not found: $d" } }
$Build = (Resolve-Path $Build).Path; $Release = (Resolve-Path $Release).Path; $Win64 = (Resolve-Path $Win64).Path
$info = Join-Path $Build "build-info.txt"
if (-not (Test-Path $info) -or (Get-Content $info -Raw) -notmatch "mod=$Commit") { Stop-Here "$Build is not the expected build." }

# The three places must hold the same build.
foreach ($f in Get-ChildItem $Build -Recurse -File) {
    $rel = $f.FullName.Substring($Build.Length + 1)
    $want = (Get-FileHash $f.FullName).Hash
    foreach ($place in $Release, $Win64) {
        $p = Join-Path $place $rel
        if (-not (Test-Path $p) -or (Get-FileHash $p).Hash -ne $want) { Stop-Here "$rel is not the same in $place" }
    }
}
foreach ($need in "dwmapi.dll", "ue4ss/UE4SS.dll", "ue4ss/UE4SS-settings.ini", "ue4ss/Mods/mods.txt", "ue4ss/Mods/E33Coop/dlls/main.dll") {
    if (-not (Test-Path (Join-Path $Release $need))) { Stop-Here "$need is missing in $Release" }
}
# The mod refuses to connect when the two lists of gameplay mods differ.
$here = (Get-ModList $Win64) -join ", "; $packed = (Get-ModList $Release) -join ", "
if ($here -ne $packed) { Stop-Here "this PC has other gameplay mods [$here] than release\game [$packed]" }
$paks = @(Get-PakMods $Win64)
if ($paks) { Stop-Here "this PC has other mods in Content\Paks, remove them first: $($paks -join ', ')" }
if (-not (Select-String -Path (Join-Path $Release "ue4ss/Mods/mods.txt") -Pattern '^\s*E33Coop\s*:\s*1' -Quiet)) { Stop-Here "E33Coop is not turned on in release\game\ue4ss\Mods\mods.txt" }

$stage = Join-Path ([IO.Path]::GetTempPath()) ("e33pack-" + [guid]::NewGuid().ToString("N"))
$game = Join-Path $stage "game"
New-Item -ItemType Directory -Force $game | Out-Null
foreach ($n in "dwmapi.dll", "ue4ss", "build-info.txt") { Copy-Item (Join-Path $Release $n) $game -Recurse -Force }
$mod = Join-Path $game "ue4ss/Mods/E33Coop"
foreach ($n in "logs", "update", "remote", "remotetest.txt", "Installer E33 Coop.exe") {
    $p = Join-Path $mod $n
    if (Test-Path $p) { Remove-Item $p -Recurse -Force }
}
Get-ChildItem (Join-Path $game "ue4ss") -Recurse -File | Where-Object { $_.Name -like "*.dmp" -or $_.Name -like "UE4SS*.log" } | Remove-Item -Force
Set-UpdatesOff (Join-Path $mod "settings.ini")
Set-UpdatesOff (Join-Path $Win64 "ue4ss/Mods/E33Coop/settings.ini")

foreach ($n in "common.ps1", "install.ps1", "get-logs.ps1", "LICENSE.txt") {
    $p = Join-Path $PSScriptRoot $n
    if (-not (Test-Path $p)) { Stop-Here "$n is missing next to pack.ps1" }
    Copy-Item $p $stage
}
# Written here and not kept as files: git would turn their line ends into LF, which cmd.exe can misread.
foreach ($c in @{ cmd = "Install.cmd"; ps1 = "install.ps1" }, @{ cmd = "Get logs.cmd"; ps1 = "get-logs.ps1" }) {
    $l = "@echo off", "if not exist ""%~dp0$($c.ps1)"" (", "  echo Extract the whole zip first: right-click it, then Extract All.", "  pause", "  exit /b 1", ")",
         "powershell -NoProfile -ExecutionPolicy Bypass -File ""%~dp0$($c.ps1)""", "pause", ""
    [IO.File]::WriteAllText((Join-Path $stage $c.cmd), ($l -join "`r`n"))
}
[IO.File]::WriteAllText((Join-Path $stage "SOURCE.txt"), "E33 Coop by kipavy (GPL-3.0, see LICENSE.txt), modified.`r`nOriginal: https://github.com/kipavy/e33-coop`r`nSource of this build: https://github.com/slysnake9795/e33-coop commit $Commit`r`n")
[IO.File]::WriteAllText((Join-Path $stage "game-build.txt"), (Get-GameBuild $Win64))
$lines = foreach ($f in Get-ChildItem $game -Recurse -File) { "{0}  {1}" -f (Get-FileHash $f.FullName).Hash, $f.FullName.Substring($game.Length + 1).Replace("\", "/") }
[IO.File]::WriteAllText((Join-Path $stage "files.txt"), ($lines -join "`r`n"))

if (Test-Path $Out) { Remove-Item $Out -Force }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $Out
Remove-Item $stage -Recurse -Force
Backup-Saves
Write-Host "Packed $(@($lines).Count) files, auto-update off on this PC: $(Test-UpdatesOff (Join-Path $Win64 'ue4ss/Mods/E33Coop/settings.ini'))"
Write-Host "Copy this file to the other PC: $Out"
Write-Host (Test-Path $Out)
