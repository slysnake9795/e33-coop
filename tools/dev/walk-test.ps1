# Can the mod walk one of the game's own followers (Lune) where it wants? Step 1 of free characters.
#   powershell -ExecutionPolicy Bypass -File walk-test.ps1 -Build "...\build-87"
# One launch, no second player, nothing to press. Loads the COPY of a save that the other tests use (e33coop-test\REPEAT.sav), autosave off.
# The player walks out and back once. Then Lune walks that same way alone, steered in five different ways, and waits at the end each time.
# After that: a fight while she is away, the walk again, a change of area and back, the walk again.
# -AsLune: the player becomes Lune instead. Does Gustave's follower show up, can he be steered, also at a sprint, after a fight and an area change?
# And can a follower be brought into the camp, where the game has none?
# The save folder is copied when the game starts and compared at the end: anything that changed is put back.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [switch]$AsLune,
    [int]$TimeoutSec = 1000,
    [int]$PictureEvery = 2,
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
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + $(if ($AsLune) { "-aslune" } else { "-walk" })
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch | Out-Null
$was = $null
$savesOk = $true
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $wait = @{ do = "wait_world"; s = 3; timeout = 120 }
    function Follower($op, $more = @{}) { $h = @{ do = "follower"; op = $op }; foreach ($k in $more.Keys) { $h[$k] = $more[$k] }; $h }
    $camp = @{ do = "change_map"; level = "Level_Camp_Main" }, @{ do = "wait"; s = 5 }, $wait
    $home2 = @{ do = "change_map"; level = "Level_SpringMeadows_Main_V2" }, @{ do = "wait"; s = 5 }, $wait
    if ($AsLune) {
        $gustave = (Follower "walk" @{ method = "quiet"; hero = "Noah"; go_s = 20 })
        $steps = @($wait, (Follower "watch" @{ s = 2 }), (Follower "play" @{ hero = "Lune" }), (Follower "show" @{ hero = "Noah" }), (Follower "dump"), (Follower "watch" @{ s = 4 }))
        $steps += (Follower "scout" @{ far = 2500 }), (Follower "watch" @{ s = 5 }), $gustave, (Follower "watch" @{ s = 2 }), (Follower "walk" @{ method = "quiet"; hero = "Noah"; sprint = $true; go_s = 20 }), (Follower "watch" @{ s = 2 })
        # The fight, with him away.
        $steps += (Follower "walk" @{ method = "quiet"; hero = "Noah"; keep = $true; hold_s = 2; go_s = 20 }), (Follower "enemies_on"), @{ do = "world_battle"; timeout = 300 }, $wait
        $steps += (Follower "watch" @{ s = 6 }), (Follower "release"), (Follower "show" @{ hero = "Noah" }), (Follower "scout"), $gustave, (Follower "enemies_on")
        # The camp, then back.
        $steps += $camp; $steps += (Follower "watch" @{ s = 4 }), (Follower "show" @{ hero = "Noah" }), (Follower "watch" @{ s = 4 })
        $steps += $home2; $steps += (Follower "watch" @{ s = 4 }), (Follower "show" @{ hero = "Noah" }), (Follower "scout"), $gustave
        # Gustave again.
        $steps += (Follower "play" @{ hero = "Frey" }), (Follower "show" @{ hero = "Lune" }), (Follower "walk" @{ method = "quiet"; hero = "Lune"; go_s = 20 })
    } else {
        $steps = @($wait, (Follower "dump"), (Follower "watch" @{ s = 4 }), (Follower "scout"), (Follower "watch" @{ s = 3 }))
        foreach ($m in "input", "quiet", "quiet2", "moveto", "place") { $steps += (Follower "walk" @{ method = $m }); $steps += (Follower "watch" @{ s = 2 }) }
        # The fight, with her away.
        $steps += (Follower "walk" @{ method = "best"; keep = $true; hold_s = 2 }), (Follower "enemies_on"), @{ do = "world_battle"; timeout = 300 }, $wait
        $steps += (Follower "release"), (Follower "watch" @{ s = 6 }), (Follower "scout"), (Follower "walk" @{ method = "best" })
        # Another area and back.
        $steps += (Follower "enemies_on"), @{ do = "change_map"; level = "Level_Camp_Main" }, @{ do = "wait"; s = 5 }, $wait, (Follower "watch" @{ s = 5 })
        $steps += @{ do = "change_map"; level = "Level_SpringMeadows_Main_V2" }, @{ do = "wait"; s = 5 }, $wait, (Follower "watch" @{ s = 5 }), (Follower "scout"), (Follower "walk" @{ method = "best" })
    }
    $sc = [ordered]@{
        name = "walk_test"; save = "e33coop-test/REPEAT"
        actions = @(@{ type = "attack" }); defense = @("fail"); immortal_heroes = $true; enemy_hp = @(@{ turn = 1; pct = 5 })
        timeout_s = $TimeoutSec; max_turns = 40; explore = $steps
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
            try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"tr_step"' -Quiet } catch { }
            if ($ready) { Write-Host "Running. The game closes by itself at the end." }
        }
        if ($ready) { Save-Picture $batch }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "Still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep 5
    if (-not $log) { $log = Get-ChildItem $batch -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
    if (-not $log) { throw "the mod wrote no log" }
    $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $batch; Write-Host "BAD the game crashed, crash file copied" }
    $seen = @(& $ev '"ev":"fl_found"')
    Write-Host "$(if ($seen) { 'OK ' } else { 'BAD' }) followers in the level: $(@($seen | ForEach-Object { "$($_.data.hero)$(if ($_.data.hidden) { ' (hidden)' })" }) -join ', ')"
    foreach ($w in @(& $ev '"ev":"fl_walk",')) {
        $d = $w.data
        $text = if ($d.why -eq "no follower") { "no follower there" } elseif ($d.reached) { "arrived after $([Math]::Round($d.went_s, 1)) s" } else { "did not arrive, closest $($d.closest)" }
        if ($null -ne $d.jumps) { $text += ", top speed $($d.top_speed), jumps $($d.jumps + $d.jumps_waiting), pulled away while waiting $($d.drift_waiting)"; if ($d.why -eq "done") { $text += ", $(if ($d.back_s -ge 0) { 'followed again after ' + [Math]::Round($d.back_s, 1) + ' s' } else { 'did not follow again' })" } }
        Write-Host "$(if ($d.reached) { 'OK ' } else { '   ' }) way '$($d.method)': $text"
    }
    foreach ($p in @(& $ev '"ev":"fl_played"')) { Write-Host "    the player now looks like: $($p.data.looks_like)" }
    foreach ($w in @(& $ev '"ev":"fl_show",')) { $d = $w.data; Write-Host "$(if ($d.seen) { 'OK ' } else { '   ' }) follower $($d.hero), way '$($d.way)': $(if ($d.seen) { 'visible' } elseif ($d.there) { 'there but hidden' } else { 'not there' })" }
    $end = @(& $ev '"ev":"tr_result"')
    foreach ($r in $end) { Write-Host "$(if ($r.data.reason -eq 'explore done') { 'OK ' } else { 'BAD' }) the run ended: $($r.data.reason)" }
    if (-not $end) { Write-Host "BAD the run did not reach its end" }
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
