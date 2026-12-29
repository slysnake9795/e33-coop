# Pick four heroes by hand in the game's own team menu, then see that team in a normal fight.
#   powershell -ExecutionPolicy Bypass -File team-menu.ps1 -Build "...\build-48"
# One launch, no second player. Loads the COPY of a save that the other tests use (e33coop-test\REPEAT.sav) with autosave off, and adds
# Maelle and Sciel to the heroes you own, in memory only. The team itself is left alone: the fourth hero gets in through the menu or not at all.
# In the game: open the menu, change the team, close the menu, press F9 for a fight with that team. After the fight you can do it again.
# You play every hero yourself. Heroes are healed at the start of every turn. Close the game when you are done.
# The save folder is copied when the game starts and compared at the end: anything that changed is put back.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [string]$Encounter = "SM_Portier*1Lancelier*1Volester*1",
    [int]$TimeoutSec = 5400,
    [int]$PictureEvery = 3,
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
$keep = "$dll.before-four-heroes"   # same name as four-heroes.ps1: either script puts back what the other one left
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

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
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}

$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-team"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch | Out-Null
$was = $null
$savesOk = $true
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $steps = @(@{ do = "wait_world"; s = 1 })
    foreach ($i in 1..8) { $steps += @{ do = "wait_key"; timeout = $TimeoutSec }; $steps += @{ do = "wait_world"; s = 1; timeout = $TimeoutSec }; $steps += @{ do = "trigger"; timeout = 600 } }
    $sc = [ordered]@{
        name = "team_menu"; save = "e33coop-test/REPEAT"; encounter = $Encounter
        add_heroes = @("Maelle", "Sciel")   # no "party": the team is the one in the menu, also for the fight
        manual = $true; sound = $true; defense = @("manual"); immortal_heroes = $true
        timeout_s = $TimeoutSec; max_turns = 1000; explore = $steps
        launch_args = @("-e33updates=off"); expect = @{ battle_end = "any" }
    }
    $scenario = Join-Path $batch "scenario.json"
    [IO.File]::WriteAllText($scenario, ($sc | ConvertTo-Json -Depth 8))   # no BOM
    Write-Host "Starting the game. It goes past the title screen and loads the test save by itself."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$batch"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    # Now, and not earlier: Steam may bring saves from its cloud just before the game starts.
    Copy-Item $Saves $safe -Recurse
    $was = Get-Files $safe
    $log = $null; $ready = $false
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec + 120) {
        Start-Sleep $PictureEvery
        if (-not $log) { $log = Get-ChildItem $batch -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if ($log -and -not $ready) {
            try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"tr_step".*"do":"wait_key"' -Quiet } catch { }
            if ($ready) { Write-Host "Ready: open the menu and pick your team. Close the menu, then F9 starts the fight. Close the game when you are done." }
        }
        if ($ready) { Save-Picture $batch }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "Still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep 5
    if (-not $log) { $log = Get-ChildItem $batch -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
    if (-not $log) { throw "the mod wrote no log" }
    $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $batch; Write-Host "BAD the game crashed, crash file copied" }
    $title = @{ Frey = "Gustave" }
    $nice = { param($n) if ($title[$n]) { $title[$n] } else { $n } }
    $added = @(& $ev '"ev":"story_hero_added"' | ForEach-Object { $_.data.hero })
    Write-Host "$(if ($added.Count -eq 2) { 'OK ' } else { 'BAD' }) heroes made available: $($added -join ', ')"
    & $ev '"ev":"tr_party"' | ForEach-Object { Write-Host "    team when the save was loaded: $(@("$($_.data.party)".Split(',') | ForEach-Object { & $nice $_ }) -join ', ')" }
    $lim = @(& $ev '"ev":"four_limit".*"team menu"' | Where-Object { $_.data.found -eq 2 })
    Write-Host "$(if ($lim) { 'OK ' } else { 'BAD' }) limit of the team menu raised to four"
    $fights = @(& $ev '"ev":"four_heroes_in"')
    foreach ($f in $fights) {
        $in = @("$($f.data.heroes)".Split(",") | Where-Object { $_ } | ForEach-Object { & $nice $_.Split(":")[0] })
        Write-Host "$(if ($in.Count -eq 4) { 'OK ' } else { '   ' }) fight with $($in.Count): $($in -join ', ')"
    }
    if (-not $fights) { Write-Host "    no fight was started" }
    foreach ($g in @(& $ev '"ev":"tr_turn"' | Where-Object { $_.data.player -and -not $_.data.counter } | Group-Object { $_.data.actor })) { Write-Host "    $($g.Name): $($g.Count) turns" }
    & $ev '"ev":"tr_result"' | ForEach-Object { Write-Host "    the test ended by itself: $($_.data.reason)" }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    Copy-Item $keep $dll -Force
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back) { Remove-Item $keep }
    if ($was) {
        try {
            $now = Get-Files $Saves
            $changed = @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            $extra = @($now.Keys | Where-Object { -not $was.ContainsKey($_) })
            foreach ($f in $changed) { $to = Join-Path $Saves $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe $f) $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $Saves $f) $to -Force }
            $now = Get-Files $Saves
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out$(if ($changed -or $extra) { " (copy kept in $safe)" })"
            if ($savesOk -and -not $changed -and -not $extra) { Remove-Item $safe -Recurse -Force }
        } catch { $savesOk = $false; Write-Host "BAD could not check the saves: $($_.Exception.Message). The copy is in $safe" }
    }
}
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host ($back -and $savesOk)
