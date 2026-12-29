# Does the game accept a fourth hero? One player, no co-op. Maelle and Sciel are added in memory to a COPY of the test save (REPEAT.sav).
#   powershell -ExecutionPolicy Bypass -File four-heroes.ps1 -Build "...\build-39"
# One launch by default (-Stages "four,three,plain" for all):
#   four:  Gustave, Lune, Maelle and Sciel. The test raises the game's limit of three in memory and gives the fourth a spot, because the arenas only have three
#   three: Gustave, Lune and Maelle. If this one fails too, the trouble is the added heroes, not their number
#   plain: four heroes, and the game places the fourth by itself (known since 2026-12-29: it refuses the fourth, "team is already full")
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Takes a picture of the game window every few seconds. Close the game first; Steam open.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [string]$Stages = "four",
    [string]$Encounter = "SM_Portier*1Lancelier*1Volester*1",
    [int]$MaxTurns = 22,
    [string]$CameraBack = "1.25,1.45,1.7",   # overview camera with four heroes: times the game's distance, the next one every 7 turns
    [int]$Seed = 1234,
    [int]$TimeoutSec = 480,
    [int]$PictureEvery = 5,
    [string]$Win64 = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Binaries\Win64",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 8)) }   # no BOM
function Save-Picture($dir) {
    try {
        $png = Join-Path $dir "tmp.png"
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-four")
New-Item -ItemType Directory -Force $batch | Out-Null
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        New-Item -ItemType Directory -Force $dir | Out-Null
        $party = @("Frey", "Lune", "Maelle")
        if ($stage -ne "three") { $party += "Sciel" }
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario ([ordered]@{
            name = "four_heroes_$stage"; save = "e33coop-test/REPEAT"; encounter = $Encounter
            add_heroes = @("Maelle", "Sciel"); party = $party; fourth_spot = ($stage -eq "four"); camera_back = @($CameraBack.Split(",") | ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
            timeout_s = ($TimeoutSec - 60); action_delay_s = 1.5; combo_auto_success = 0; max_turns = $MaxTurns
            launch_args = @("-e33role=host", "-e33transport=steam", "-e33seed=$Seed", "-e33updates=off")
            actions = @(@{ type = "attack"; target = 0 }); defense = @("dodge", "fail", "parry")
            immortal_heroes = $true; heal_enemies = $true; enemy_hp_x = 100
            expect = @{ battle_end = "any" }
        })
        Write-Host "Launch '$stage': starting the game. Hands off until it closes by itself."
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
        $log = $null; $fight = $false
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) {
            Start-Sleep $PictureEvery
            if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
            if ($log -and -not $fight) { try { $fight = Select-String -Path $log.FullName -Pattern '"ev":"(battle_trigger|tr_turn)"' -Quiet } catch { } }
            if ($fight) { Save-Picture $dir }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep 8   # let Steam notice that the game has closed
        $res = Join-Path $dir "result.json"
        if (-not (Test-Path $res)) {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   no result written (crash, freeze or timeout). Crash files copied: $($dmp.Count)"
        } else { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if (-not $log) { Write-Host "   BAD no log"; continue }
        Select-String -Path $log.FullName -Pattern '"ev":"story_hero_added"' | ForEach-Object { $e = $_.Line | ConvertFrom-Json; Write-Host "   added $($e.data.hero): level $($e.data.level), $($e.data.hp) HP, weapon $($e.data.weapon)" }
        $turns = @(Select-String -Path $log.FullName -Pattern '"ev":"tr_turn"' | ForEach-Object { $_.Line | ConvertFrom-Json })
        $in = @(); if ($turns) { $in = @($turns[0].data.state.players) }
        Write-Host "   $(if ($in.Count -eq $party.Count) { 'OK ' } else { 'BAD' }) $($in.Count) of $($party.Count) heroes in the fight, $($turns.Count) turns"
        foreach ($h in $in) {
            $n = @($turns | Where-Object { $_.data.actor -eq $h.name }).Count
            Write-Host "   $(if ($n) { 'OK ' } else { 'BAD' }) $($h.name) on spot $($h.spot): $n turns played"
        }
    }
} finally {
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    Copy-Item $keep $dll -Force
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back) { Remove-Item $keep }
}
$zip = "$batch.zip"
Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
