# Each player walks as their own hero and sees the other's (step 2 of free characters), tested on one PC without a second player.
#   powershell -ExecutionPolicy Bypass -File own-heroes.ps1 -Build "...\build-NN"
# Two launches, nothing to press:
#   leader: the game is Dan's side (Gustave leads). First alone, for the frame rate. Then fakepeer.exe joins as Lune's player: she walks the
#           leader's way a moment later and goes in circles when he stands still. Walk, sprint, a fight, the camp and back. Everything is recorded.
#   joined: the game joins that recording as Lune's player. It must play Lune, walk where she wants (-e33freewalk=1: the real W key, a
#           walk, standing still, the lead for a moment, brought over when far away), and see Gustave where the leader is.
# -Hands with -From: only her side, and a person plays her: items, a fight (the recorded one begins when hers does and plays by itself, once), and the
#   way out of the area (Home puts her beside an item, F9 sets off the way out from anywhere). A stand-in Gustave walks behind her. The game closes after she left the area, or earlier by hand.
# -Hands -Scenes with -From: the same, but for talks and cutscenes. Home puts her beside someone to talk to (nobody around: to the camp, then Home
#   again), F9 where a cutscene starts, from any area. The game closes a moment after a cutscene is over, or earlier by hand. Then a second launch by
#   itself: the leader's side. The stand-in Lune sends what her game sent for that cutscene, and for a talk with the gramophone in an earlier run (-Talk),
#   and last both touch the gramophone in the same moment.
# -Scenes without -Hands: only that second launch, with the newest cutscene and talk that a person started in an earlier run.
# -Hands -Moves with -From: climbing, ledges, ropes, grapples, jumps and the camp. The hero is flown over the area once to find the spots (25 s), then
#   F9 puts her beside the next one and Home back to it. The stand-in Gustave does everything she did, 4 seconds later, so the person sees at once
#   how the other hero looks doing it. After the camp F9 ends the test.
# -From latest: the newest run in -Work whose recording of the leader's side has the fight that Lune asked for (an -Errand run has none, and the
#   stand-in stops at once with it).
# -Errand: only the leader's side, nothing to press. The stand-in Lune picks up an item 69 m from Gustave, then leaves the area by the way out, with the
#   messages her game sent in the build 110 test. His game has to get the item and come along to the world map, where Lune doesn't walk freely.
# Loads the COPY of a save that the other tests use (e33coop-test\REPEAT.sav), autosave off. Saves and the installed build are put back at the
# end, also after an error or Ctrl+C (same way as walk-test.ps1). Needs fakepeer.exe (CI artifact e33coop-tools) under this script's folder.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [string]$Stages = "leader,joined",
    [int]$TimeoutSec = 600,
    [int]$PictureEvery = 3,
    [string]$From = "",      # folder of an earlier run: its recording of the leader's side is used again, only 'joined' runs
    [string]$FakePeer = "",
    [switch]$Hands,
    [switch]$Scenes,
    [switch]$Moves,
    [switch]$Errand,
    [string]$Talk = "",      # recording-client.jsonl with the gramophone talk; empty: the newest one in -Work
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
if (-not $FakePeer) { $FakePeer = Get-ChildItem $PSScriptRoot -Recurse -Filter "fakepeer.exe" | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { $_.FullName } }
if (-not $FakePeer) { Write-Host "STOP: fakepeer.exe not found under $PSScriptRoot"; exit 1 }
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

function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 8)) }   # no BOM
function Follower($op, $more = @{}) { $h = @{ do = "follower"; op = $op }; foreach ($k in $more.Keys) { $h[$k] = $more[$k] }; $h }

$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-own"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$was = $null
$savesOk = $true
$peer = $null
$rec = Join-Path $batch "leader\recording.jsonl"
$snapshot = Join-Path $safe "joined-snapshot.sav"   # a save: not in the zip either
if ($From -eq "latest") {
    $asked = '"dir":"c2h","type":"BattleStart".*"msg":\{"type":"BattleStart","battle":0,'
    $From = Get-ChildItem $Work -Directory -Filter "*-own" | Sort-Object Name -Descending | Where-Object {
        $r = Join-Path $_.FullName "leader/recording.jsonl"
        (Test-Path $r) -and (Test-Path (Join-Path $_.FullName "leader/snapshot.sav")) -and (Select-String -Path $r -Pattern $asked -Quiet)
    } | Select-Object -First 1 | ForEach-Object { $_.FullName }
    if (-not $From) { Write-Host "STOP: no earlier run with a recording and a fight in $Work"; exit 1 }
}
if ($From) {
    $old = Join-Path $From "leader\recording.jsonl"; $oldSave = Join-Path $From "leader\snapshot.sav"
    if ((Test-Path $old) -and (Test-Path $oldSave)) { $rec = $old; $snapshot = $oldSave; $Stages = "joined"; Write-Host "Only her side this time: your side was recorded in $From" }
    elseif ($Hands) { Write-Host "STOP: no recording in $From"; exit 1 }
    else { Write-Host "No recording in $From, both sides run." }
}
if ($Hands) {
    if (-not $From) { Write-Host "STOP: -Hands needs -From"; exit 1 }
    $PictureEvery = [Math]::Max($PictureEvery, 10)   # each picture costs frames
}
if ($Moves -and -not $Hands) { Write-Host "STOP: -Moves needs -Hands"; exit 1 }
if ($Errand) { $Stages = "leader" }
$gramophone = '"dir":"c2h","type":"SceneStart".*BP_Dialogue_Gramophone'
$cutscene = '"dir":"c2h","type":"SceneStart".*"kind":1'
$mine = Join-Path $batch "joined/recording-client.jsonl"
if ($Scenes) {
    $Stages = if ($Hands) { "joined,scenes" } else { "scenes" }
    if (-not $Hands) {
        $mine = Get-ChildItem (Join-Path $Work "*-own/joined/recording-client.jsonl") | Where-Object { Select-String -Path $_.FullName -Pattern $cutscene -Quiet } |
            Sort-Object FullName | Select-Object -Last 1 | ForEach-Object { $_.FullName }
        if (-not $mine) { Write-Host "STOP: no earlier run in $Work has a cutscene that Lune started"; exit 1 }
        Write-Host "The cutscene that Lune started in $mine"
    }
    if (-not $Talk) {
        $Talk = Get-ChildItem (Join-Path $Work "*-own/joined/recording-client.jsonl") | Where-Object { Select-String -Path $_.FullName -Pattern $gramophone -Quiet } |
            Sort-Object FullName | Select-Object -Last 1 | ForEach-Object { $_.FullName }
    }
    if (-not $Talk) { Write-Host "No earlier run has the gramophone talk: the second launch only plays the cutscene." }
}
$wait = @{ do = "wait_world"; s = 3; timeout = 150 }
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        New-Item -ItemType Directory -Force $dir | Out-Null
        $replay = $stage -eq "scenes"   # the leader's side of what a person started as Lune
        $leader = $stage -eq "leader" -or $replay
        if ($replay) {
            $cut = (Test-Path $mine) -and (Select-String -Path $mine -Pattern $cutscene -Quiet)
            if ((Test-Path $mine) -and (Select-String -Path $mine -Pattern $gramophone -Quiet)) { $Talk = $mine }
            if (-not $cut) { Write-Host "BAD no cutscene was sent in the first launch, so your side only gets the talk" }
            if (-not $cut -and -not $Talk) { continue }
        }
        $sc = [ordered]@{
            name = "own_heroes_$stage"; timeout_s = $TimeoutSec; max_turns = 40; close_pause = $true
            actions = @(@{ type = "attack" }); defense = @("fail"); immortal_heroes = $true; expect = @{ battle_end = "any" }
        }
        if ($leader) {
            $sc.save = "e33coop-test/REPEAT"
            $sc.enemy_hp = @(@{ turn = 1; pct = 5 })
            $sc.add_heroes = @("Maelle", "Sciel"); $sc.party = @("Frey", "Lune", "Maelle", "Sciel")   # their followers must not be seen
            $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33owners=Lune:1", "-e33ownheroes=1", "-e33freewalk=1", "-e33freefights=1", "-e33seed=1234", "-e33updates=off")
            $steps = @($wait, (Follower "scout" @{ far = 2500 }), (Follower "run"), (Follower "watch" @{ s = 6 }))   # alone: the frame rate to compare with
            $steps += @{ do = "wait_join"; players = 1; timeout = 200 }, $wait, @{ do = "wait"; s = 4 }
            $steps += (Follower "run"), (Follower "run" @{ sprint = $true }), (Follower "watch" @{ s = 14 })
            $steps += @{ do = "battle"; timeout = 120 }, $wait,   # she starts it (fight_after_still_s)
                (Follower "watch" @{ s = 3 }), (Follower "home"), (Follower "run")
            $steps += @{ do = "change_map"; level = "Level_Camp_Main" }, @{ do = "wait"; s = 5 }, $wait, (Follower "watch" @{ s = 14 })
            $steps += @{ do = "change_map"; level = "Level_SpringMeadows_Main_V2" }, @{ do = "wait"; s = 5 }, $wait, (Follower "watch" @{ s = 3 }), (Follower "home"), (Follower "watch" @{ s = 2 })
            $steps += (Follower "run" @{ sprint = $true }), (Follower "watch" @{ s = 20 })
            $hero = @{ hero = "Lune"; behind_s = 0.6; circle = 250; fight_after_still_s = 10 }
            if ($Errand) {
                $steps = @(@{ do = "wait_join"; players = 1; timeout = 200 }, $wait, @{ do = "wait"; until = "interactions_replayed"; is = ">=1"; timeout = 90 }, @{ do = "wait"; s = 5 })
                $steps += @{ do = "wait"; until = "map_changes_followed"; is = ">=1"; timeout = 90 }, @{ do = "wait"; s = 3 }, $wait, @{ do = "wait"; s = 12 }
                $hero.Remove("fight_after_still_s")
                $hero.plan = @(
                    @{ after_s = 12; at = @(-9104, 11047, -333); interact = "/Game/Levels/SpringMeadows/Level_SpringMeadows_Main_V2.Level_SpringMeadows_Main_V2:PersistentLevel.BP_Chest_Regular3_6" },
                    @{ after_s = 30; at = @(-53605, 14463, 4928); level = "Level_WorldMap_Main_V2"; spawn = "Level.SpawnPoint.WorldMap.SpringMeadowsEntry" })
            }
            if ($replay) {
                $hero.Remove("fight_after_still_s"); $hero.circle = 0
                $camp = @(@{ do = "change_map"; level = "Level_Camp_Main" }, @{ do = "wait"; s = 5 }, $wait)
                $until = { param($what, $n) @{ do = "wait"; until = $what; is = ">=$n"; timeout = 60; soft = $true } }
                $over = @(@{ do = "wait_dialogue_end"; timeout = 400 }, @{ do = "wait"; s = 12 }, @{ do = "wait_dialogue_end"; timeout = 400 })
                $steps = @(@{ do = "wait_join"; players = 1; timeout = 200 }, $wait); $hero.plan = @()
                if ($Talk) {
                    $steps += $camp + @((& $until "scenes_received" 1), (& $until "narratives_started" 1)) + $over
                    $hero.plan += @{ replay = $Talk; part = "talk"; in_level = "Level_Camp_Main"; after_s = 8 }
                }
                if ($cut) {
                    $n = $hero.plan.Count + 1
                    if ($Talk) { $steps += @{ do = "change_map"; level = "Level_SpringMeadows_Main_V2" }, @{ do = "wait"; s = 5 }, $wait }
                    $steps += @((& $until "scenes_received" $n), (& $until "narratives_started" $n)) + $over
                    $hero.plan += @{ replay = $mine; part = "cutscene"; in_level = "Level_SpringMeadows_Main_V2"; after_s = 8 }
                }
                if ($Talk) {
                    if ($cut) { $steps += $camp }
                    $steps += @(@{ do = "wait"; s = 15 }, @{ do = "interact"; actor = "BP_GPE_Manor_Gramophone_C" }, @{ do = "wait"; s = 3 }) + $over
                    $hero.plan += @{ replay = $Talk; part = "talk"; in_level = "Level_Camp_Main"; after_s = 5; at_once = $true }
                }
            }
            $script = Join-Path $dir "fakeclient.json"
            Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true
                actions = @(@{ type = "attack" }); defense = @("fail"); own_hero = $hero })
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $(if ($replay) { Join-Path $dir "recording.jsonl" } else { $rec }), "--save-out", $(if ($replay) { Join-Path $safe "scenes-snapshot.sav" } else { $snapshot }))
        } else {
            if (-not (Test-Path $rec) -or -not (Test-Path $snapshot)) { Write-Host "BAD '$stage' skipped: the leader's launch left no recording"; continue }
            $sc.join = $true
            $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33join=1", "-e33ownheroes=1", "-e33freewalk=1", "-e33freefights=1", "-e33updates=off")
            # She walks by herself: the real W key, a walk of her own and back, standing still, and the lead for a moment. Then she stays where she is.
            $steps = @($wait, (Follower "keys" @{ s = 2 }), (Follower "scout" @{ far = 800 }), (Follower "run"), (Follower "watch" @{ s = 5 }), (Follower "claim"), (Follower "watch" @{ s = 8 }))
            $steps += @(@{ do = "wait"; until = "map_changes_followed"; is = ">=2"; timeout = ($TimeoutSec - 60) }, @{ do = "wait"; s = 5 }, $wait, @{ do = "wait"; s = 8 }, (Follower "enemies_on"), (Follower "fight"))   # last: an enemy has to catch her
            $peerArgs = @("host", "--port", "7777", "--replay", $rec, "--snapshot", $snapshot, "--paced", "1", "--pilot-rate", "20")
            if ($Hands) {
                $sc.timeout_s = $TimeoutSec + 60
                $fight = Select-String -Path $rec -Pattern '"type":"BattleStart".*?"encounter":"([^"]+)"' | Select-Object -First 1 | ForEach-Object { $_.Matches[0].Groups[1].Value }
                $sc.launch_args += "-e33freeexits=1"
                $steps = @($wait, @{ do = "wait"; until = "map_changes_published"; is = ">=1"; timeout = $TimeoutSec - 60; encounter = "$fight"; exit_key = $true }, @{ do = "wait"; s = 2 }, $wait, @{ do = "wait"; s = 6 })   # F9: to the closest way out
                if ($Scenes) {
                    $keys = { param($what, $n) @{ do = "wait"; until = $what; is = ">=$n"; timeout = $TimeoutSec - 60; encounter = "$fight"; exit_key = $true; keys = "scenes" } }
                    $steps = @($wait, (& $keys "scenes_published" 1), @{ do = "wait"; s = 3 }, @{ do = "wait_dialogue_end"; timeout = $TimeoutSec }, @{ do = "wait"; s = 6 })
                }
                if ($Moves) { $steps = @($wait, @{ do = "find_spots"; timeout = 90 }, @{ do = "wait"; until = "never"; is = ">=1"; timeout = $TimeoutSec - 60; exit_key = $true; keys = "spots" }) }
                $peerArgs += @("--fight-on-request", "1", "--walk-along", "1")
                if ($Moves) { $peerArgs += @("--echo", "4") }
            }
        }
        $sc.explore = $steps
        $peerArgs += @("--timeout", "$($TimeoutSec + 240)", "--log", (Join-Path $dir "fakepeer.jsonl"))
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario $sc
        $peer = $null
        if (-not $leader) {
            $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden
            Start-Sleep 3   # without it the game would wait in its main menu
            if ($peer.HasExited) { throw "the stand-in stopped at once: $(Get-Content (Join-Path $dir 'fakepeer.jsonl') -ErrorAction SilentlyContinue | Select-String '"ev":"error"' | Select-Object -Last 1)" }
        }
        Write-Host "Launch '$stage': $(if ($leader) { 'you are Gustave, a stand-in plays Lune' } else { 'you are Lune, a recording plays Gustave' }). It loads by itself."
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
        if (-not $was) {
            # Now, and not earlier: Steam may bring saves from its cloud just before the game starts.
            Copy-Item $Saves (Join-Path $safe "saves") -Recurse
            $was = Get-Files (Join-Path $safe "saves")
        }
        $log = $null; $ready = $false
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec + 120) {
            Start-Sleep $PictureEvery
            if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
            if ($log -and -not $ready) {
                try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"tr_step"' -Quiet } catch { }
                if ($ready) { Write-Host "   $(if ($replay) { 'Running, nothing to press.' } elseif ($Scenes) { 'You are Lune now: click into the game. F9 = a cutscene. It closes by itself after it, then the game starts once more and plays by itself.' } elseif ($Moves) { 'You are Lune now: click into the game. It looks for the climbing spots first (25 seconds). Then F9 = the next spot, Home = back to it. Gustave does what you did, 4 seconds later. After the camp, F9 ends the test.' } elseif ($Hands) { 'You are Lune now: click into the game and walk. Home key = beside an item, F9 = leave the area. It closes by itself after you left the area.' } else { 'Running. The game closes by itself at the end.' })" }
            }
            # The stand-in only comes once the walk alone is done.
            if ($leader -and $ready -and -not $peer) {
                $there = $false
                try { $there = Select-String -Path $log.FullName -Pattern '"ev":"tr_step",.*"do":"wait_join"' -Quiet } catch { }
                if ($there) { $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden; Write-Host "   The stand-in player joins now." }
            }
            if ($ready) { Save-Picture $dir }
            # After a crash the game stays open behind a "Fatal Error" window until someone clicks it away.
            if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { Start-Sleep 10; break }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "BAD still open (crash or timeout), closing it"; Stop-Process -Name $proc -Force }
        Start-Sleep 6   # let Steam notice, and the stand-in finish its file
        if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
        Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Write-Host "BAD the game crashed, crash file copied" }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if (-not $log) { Write-Host "BAD the mod wrote no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        $other = if ($leader) { "Lune" } else { "Gustave" }
        if ($replay) {
            $began = @(& $ev '"ev":"coop_narrative"' | Where-Object { $_.data.active })
            $sent = @(& $ev '"ev":"coop_scene_remote"'); $res = @(& $ev '"ev":"coop_scene_sync_result"')
            $said = @(& $ev '"ev":"coop_dialogue_trigger"'); $played = @(& $ev '"ev":"coop_cinematic_trigger"')
            $tie = @(& $ev '"ev":"tr_step",.*"do":"interact"') | Select-Object -First 1
            $near = { param($list, $m) $m -and @($list | Where-Object { $_.ts -ge $m.ts - 1 -and $_.ts -lt $m.ts + 30 }).Count -gt 0 }
            if ($Talk) {
                $m = $sent | Where-Object { $_.data.sequence -like "*BP_Dialogue_*" } | Select-Object -First 1
                Write-Host "   $(if (& $near $said $m) { 'OK ' } else { 'BAD' }) she started a talk: arrived $([bool]$m), the same talk started for Gustave: $([bool](& $near $said $m))"
            }
            if ($cut) {
                $m = $sent | Where-Object { $_.data.sequence -notlike "*BP_Dialogue_*" } | Select-Object -First 1
                Write-Host "   $(if (& $near $played $m) { 'OK ' } else { 'BAD' }) she started a cutscene: arrived $([bool]$m), it started for Gustave: $([bool](& $near $played $m)) $($played.data.scene | Select-Object -Unique)"
            }
            if ($res) { Write-Host "       the mod's own look: $(@($res | Where-Object { $_.data.ok }).Count) of $($res.Count) started here" }
            Write-Host "       talks and cutscenes seen by Gustave: $($began.Count), watched to the end: $(@(& $ev '"ev":"coop_narrative"' | Where-Object { -not $_.data.active }).Count)"
            $came = @(& $ev '"ev":"free_brought"')
            Write-Host "   $(if ($came) { 'OK ' } else { 'BAD' }) brought over to her when they were apart: $($came.Count) times$(if ($came) { ' (' + (($came | ForEach-Object { "$($_.data.why), $([Math]::Round($_.data.off / 100)) m" }) -join '; ') + ')' })"
            if ($Talk -and $tie) {
                $twice = @($said | Where-Object { $_.ts -ge $tie.ts }).Count
                $took = @(& $ev '"ev":"coop_pilot_change"' | Where-Object { $_.ts -ge $tie.ts -and $_.data.to -ne 0 }).Count
                Write-Host "   $(if ($twice -eq 1 -and -not $took) { 'OK ' } else { 'BAD' }) both touched the gramophone at once: the talk started $twice time(s), Gustave kept the lead: $(-not $took)"
            } elseif ($Talk) { Write-Host "   BAD both touching the gramophone at once was not reached" }
            $lead = @(& $ev '"ev":"coop_pilot_change"') | Select-Object -Last 1
            Write-Host "   $(if ($lead -and $lead.data.to -eq 0) { 'OK ' } else { 'BAD' }) Gustave leads again at the end: $([bool]($lead -and $lead.data.to -eq 0))"
        } elseif ($Scenes) {
            $peerLog = Join-Path $dir "fakepeer.jsonl"
            $told = { param($p) if (Test-Path $peerLog) { @(Select-String -Path $peerLog -Pattern $p).Count } else { "no log" } }
            $talks = @(& $ev '"ev":"coop_dialogue_trigger"'); $cuts = @(& $ev '"ev":"coop_cinematic_trigger"')
            Write-Host "   $(if ($talks | Where-Object { $_.data.published }) { 'OK ' } elseif (-not $talks) { '   ' } else { 'BAD' }) she started a talk while Gustave led: $($talks.Count), told to your game: $(@($talks | Where-Object { $_.data.published }).Count)"
            Write-Host "       answers she picked: $(@(& $ev '"ev":"coop_choice"').Count), picks that did not count: $(@(& $ev '"ev":"coop_follower_choice"').Count)"
            Write-Host "   $(if ($cuts | Where-Object { $_.data.published }) { 'OK ' } else { 'BAD' }) she started a cutscene while Gustave led: $($cuts.Count), told to your game: $(@($cuts | Where-Object { $_.data.published }).Count)"
            Write-Host "       talks and cutscenes that arrived at your game: $(& $told '"ev":"recv".*"type":"SceneStart"')"
            $lead = @(& $ev '"ev":"coop_pilot_change"') | Select-Object -Last 1
            Write-Host "   $(if ($lead -and $lead.data.to -eq 0) { 'OK ' } else { 'BAD' }) Gustave leads again at the end: $([bool]($lead -and $lead.data.to -eq 0))"
            Write-Host "       things she touched that did nothing: $(@(& $ev '"ev":"coop_follower_interaction"').Count)"
        } elseif ($Moves) {
            $mv = @(& $ev '"ev":"hero_moves"'); $did = @($mv | Where-Object { $_.data.move -eq 0 -or ($_.data.move -ge 4 -and $_.data.move -ne 255) })
            $spots = @(& $ev '"ev":"tr_spot"')
            Write-Host "       climbing spots in the area: $(if ($spots) { ($spots | Group-Object { $_.data.what } | ForEach-Object { "$($_.Name) $($_.Count)" }) -join ', ' } else { 'none found' })"
            Write-Host "       spots you went to: $((@(& $ev '"ev":"tr_spot_key"' | Where-Object { $_.data.ok -and $_.data.what -ne 'again' }) | ForEach-Object { $_.data.what }) -join ', ')"
            Write-Host "   $(if ($did) { 'OK ' } else { 'BAD' }) she climbed, pulled up or was carried: $($did.Count) changes, kinds $((@($did | ForEach-Object { "$($_.data.move)/$($_.data.custom)" }) | Sort-Object -Unique) -join ', ')"
            $on = @(& $ev '"ev":"own_move"' | Where-Object { $_.data.on })
            Write-Host "   $(if ($on) { 'OK ' } else { 'BAD' }) Gustave was shown doing such a move: $($on.Count) times"
            $pl = @(& $ev '"ev":"own_pose"')
            Write-Host "       animations of hers shown on Gustave: $(@($pl | Where-Object { $_.data.ok }).Count) of $($pl.Count) ($((@($pl | ForEach-Object { $_.data.montage }) | Sort-Object -Unique) -join ', ')), not known here: $(@(& $ev '"ev":"own_pose_unknown"').Count)"
            $air = @(& $ev '"ev":"own_air"'); $hop = @($air | Where-Object { $_.data.jump }); $good = @($hop | Where-Object { [Math]::Abs($_.data.top - $_.data.their_top) -lt 40 })
            Write-Host "   $(if ($hop -and $good.Count -ge $hop.Count * 0.8) { 'OK ' } else { 'BAD' }) Gustave's jumps as high as hers: $($good.Count) of $($hop.Count), drops from an edge: $($air.Count - $hop.Count)"
            $camp = @(& $ev '"ev":"coop_map_load_end"' | Where-Object { $_.data.level -eq 'Level_Camp_Main' }) | Select-Object -First 1
            $there = @($camp | Where-Object { $_ } | ForEach-Object { & $ev '"ev":"own_taken"' } | Where-Object { $_.ts -gt $camp.ts })
            Write-Host "   $(if ($camp -and $there) { 'OK ' } else { 'BAD' }) the camp: loaded $([bool]$camp), Gustave there: $([bool]$there)"
        } elseif ($Hands) {
            $peerLog = Join-Path $dir "fakepeer.jsonl"
            $asked = @(& $ev '"ev":"coop_battle_request"')
            Write-Host "   $(if ($asked) { 'OK ' } else { 'BAD' }) Lune got into a fight while Gustave led, and her game asked yours for it: $(if ($asked) { "$($asked[0].data.enemy), $(@{ '0' = 'normal start'; '1' = 'she struck first'; '2' = 'the enemy struck first' }["$($asked[0].data.engage)"])" } else { 'no' })"
            $got = @(& $ev '"ev":"coop_battle_notice_received"')
            Write-Host "   $(if ($got) { 'OK ' } else { 'BAD' }) the answer came: $(if ($got) { $got[0].data.enemy } else { 'no' })"
            $odd = @(& $ev '"ev":"tr_other_fight"')
            if ($odd) { Write-Host "       it was another enemy than the recorded one, so the run ended as the fight began" }
            else { $began = @(& $ev '"ev":"coop_battle_start"'); $ended = @(& $ev '"ev":"tr_battle_end"'); Write-Host "   $(if ($began -and $ended) { 'OK ' } else { 'BAD' }) the fight: began $([bool]$began), played to its end $([bool]$ended)" }
            $items = @(& $ev '"ev":"coop_interaction"' | Where-Object { $_.data.actor -like "*Chest*" })
            $sent = if (-not (Test-Path $peerLog)) { "no log" } else { @(Select-String -Path $peerLog -Pattern '"ev":"recv".*"type":"WorldInteract".*Chest').Count }
            Write-Host "       items picked up: $($items.Count), told to your game: $sent"
            $out = @(& $ev '"ev":"coop_map_change"'); $along = @(Select-String -Path $peerLog -Pattern '"ev":"recv".*"type":"MapChange"' -ErrorAction SilentlyContinue).Count
            $arrived = @(& $ev '"ev":"coop_map_load_end"' | Where-Object { $out -and $_.ts -gt $out[0].ts })
            Write-Host "   $(if ($out -and $along -and $arrived) { 'OK ' } else { 'BAD' }) she left the area: $(if ($out) { "to $($out[0].data.level), told to your game: $along, arrived: $([bool]$arrived)" } else { 'no' })"
            Write-Host "       things she touched that did nothing: $(@(& $ev '"ev":"coop_follower_interaction"').Count)"
        }
        if ($Errand) {
            $peerLog = Join-Path $dir "fakepeer.jsonl"
            $did = @(& $ev '"ev":"coop_interaction_replayed"') | Select-Object -First 1
            Write-Host "   $(if ($did.data.ok) { 'OK ' } else { 'BAD' }) she picked up an item, and Gustave's game picked it up too: $([bool]$did.data.ok)"
            $bags = @{}   # what his bag held before and after
            foreach ($l in @(Select-String -Path $peerLog -Pattern '"ev":"recv".*"type":"WorldLeaves"' -ErrorAction SilentlyContinue)) {
                $m = ($l.Line | ConvertFrom-Json).data.msg
                if (-not $bags.ContainsKey([int]$m.seq)) { $bags[[int]$m.seq] = @{} }
                foreach ($e in $m.leaves.PSObject.Properties) { $bags[[int]$m.seq]["$($m.part) $($e.Name)"] = $e.Value }
            }
            $new = @()
            if ($bags[1] -and $bags[2]) { $new = @($bags[2].Keys | Where-Object { $bags[2][$_] -ne $bags[1][$_] } | ForEach-Object { "$_ $($bags[1][$_]) -> $($bags[2][$_])" }) }
            Write-Host "   $(if ($new) { 'OK ' } else { 'BAD' }) new in his bag: $(if ($new) { $new -join '; ' } elseif ($bags[1] -and $bags[2]) { 'nothing' } else { 'not known, his game did not say' })"
            $go = @(& $ev '"ev":"coop_map_load_end"' | Where-Object { $_.data.level -eq "Level_WorldMap_Main_V2" }) | Select-Object -First 1
            Write-Host "   $(if ($go) { 'OK ' } else { 'BAD' }) she left the area, and his game came along: $(if ($go) { "yes, loaded in $([Math]::Round($go.data.load_s)) s" } else { 'no' })"
            if ($go) {
                $free = @(& $ev '"ev":"own_taken"' | Where-Object { $_.ts -gt $go.ts }).Count
                Write-Host "   $(if ($free) { 'BAD' } else { 'OK ' }) on the world map only the leader walks: $(-not $free)"
                $lead = @(& $ev '"ev":"coop_pilot_change"') | Select-Object -Last 1
                Write-Host "   $(if ($lead.data.to -eq 0) { 'OK ' } else { 'BAD' }) Gustave leads again: $($lead.data.to -eq 0)"
            }
        }
        $taken = @(& $ev '"ev":"own_taken"')
        Write-Host "   $(if ($taken.Count -ge 3 -or $Hands -or (($Errand -or $replay) -and $taken)) { 'OK ' } else { 'BAD' }) $other's body steered by the mod: $($taken.Count) times (start, after the fight, after each area)"
        $states = @(& $ev '"ev":"own_state"')
        $seen = @($states | ForEach-Object { $_.data.bodies } | Where-Object { $_.frames -gt 0 })
        if ($seen) {
            $avg = ($seen | Measure-Object off -Average).Average; $max = ($seen | Measure-Object off_max -Maximum).Maximum
            Write-Host "   $(if ($avg -lt 100) { 'OK ' } else { 'BAD' }) distance between $other's body and the real place: $([Math]::Round($avg)) on average, $max at most (100 = 1 meter)"
        } else { Write-Host "   BAD $other was never steered" }
        # Every body the game made, as seen four times a second during the test's own steps.
        $body = if ($leader) { "Lune" } else { "Noah" }
        $late = @(& $ev '"ev":"own_taken"') | Select-Object -First 1 | ForEach-Object { $_.ts + 3 }
        $pos = @(& $ev '"ev":"fl_pos"' | Where-Object { $late -and $_.ts -gt $late })
        if ($pos) {
            $bad = @($pos | Where-Object { @($_.data.followers | Where-Object { -not $_.hidden -and $_.hero -ne $body }).Count })
            $any = @($pos | Where-Object { @($_.data.followers | Where-Object { $_.hero -in "Maelle", "Sciel" }).Count })
            Write-Host "   $(if (-not $any) { 'BAD' } elseif ($bad.Count -le $pos.Count * 0.03) { 'OK ' } else { 'BAD' }) other followers: there in $($any.Count) of $($pos.Count) looks, seen in $($bad.Count)"
        }
        Write-Host "       hidden by the mod: $((@(& $ev '"ev":"own_hidden"') | ForEach-Object { $_.data.hero } | Sort-Object -Unique) -join ', ')"
        $jumps = @(& $ev '"ev":"own_jump"')
        $held = @(& $ev '"ev":"own_blocked"')
        Write-Host "       held up by the ground and carried on: $(($seen | Measure-Object glides -Sum).Sum) times$(if ($held) { ', first at ' + $held[0].data.x + ', ' + $held[0].data.y })"
        if (& $ev '"ev":"own_placing"') { Write-Host "       $other could not walk somewhere and was placed instead (slides)" }
        Write-Host "       visible jumps: $($jumps.Count)$(if ($jumps) { ' (' + (($jumps | Group-Object { $_.data.why } | ForEach-Object { "$($_.Name) $($_.Count)" }) -join ', ') + ')' })"
        $want = if ($leader) { "Frey" } else { "Lune" }
        $me = @($states | ForEach-Object { $_.data.me } | Where-Object { $_ })
        $right = @($me | Where-Object { $_ -eq $want }).Count
        Write-Host "   $(if ($me.Count -and $right -eq $me.Count) { 'OK ' } else { 'BAD' }) this side plays $(if ($leader) { 'Gustave' } else { 'Lune' }): $right of $($me.Count) looks, set by the mod $(@(& $ev '"ev":"own_hero"').Count) times"
        if (-not $leader -and -not $Hands) {
            $k = @(& $ev '"ev":"fl_keys"') | Select-Object -First 1
            if (-not $k) { Write-Host "   BAD the W key was never tried" }
            elseif (-not $k.data.pressed) { Write-Host "       the W key was not pressed: the game was not the window in front" }
            else { Write-Host "   $(if ($k.data.moved -gt 150) { 'OK ' } else { 'BAD' }) her own W key moved her $([Math]::Round($k.data.moved / 100, 1)) m in 2 s" }
            $claim = @(& $ev '"ev":"fl_claim"') | Select-Object -First 1
            $walk = @(& $ev '"ev":"fl_run"') | Select-Object -First 1
            $still = @($claim | Where-Object { $walk } | ForEach-Object { & $ev '"ev":"fl_pos"' } | Where-Object { $_.data.what -eq "watch" -and $_.ts -gt $walk.ts + 1 -and $_.ts -lt $claim.ts })
            if ($still.Count -gt 5) {
                $x = $still | ForEach-Object { $_.data.px } | Measure-Object -Minimum -Maximum; $y = $still | ForEach-Object { $_.data.py } | Measure-Object -Minimum -Maximum
                $drift = [Math]::Sqrt([Math]::Pow($x.Maximum - $x.Minimum, 2) + [Math]::Pow($y.Maximum - $y.Minimum, 2))
                Write-Host "   $(if ($drift -lt 60) { 'OK ' } else { 'BAD' }) she stands still when she wants to, Gustave's way doesn't pull her: moved $([Math]::Round($drift / 100, 1)) m"
            } else { Write-Host "   BAD she was never seen standing still by herself" }
            $gave = @(& $ev '"ev":"coop_pilot_change"' | Where-Object { $_.data.why -eq "given back" })
            Write-Host "   $(if ($claim.data.ok -and $gave) { 'OK ' } else { 'BAD' }) the lead: taken $([bool]$claim.data.ok), given back $($gave.Count) times"
            $f = @(& $ev '"ev":"fl_fight"') | Select-Object -First 1
            $rq = @(& $ev '"ev":"coop_battle_request"') | Select-Object -Last 1
            if (-not $f) { Write-Host "   BAD the fight at the end was never tried" }
            else { Write-Host "   $(if ($rq) { 'OK ' } else { 'BAD' }) an enemy caught her while Gustave led, and her game asked yours for the fight: $(if ($rq) { $rq.data.enemy } else { 'no' })" }
            $brought = @(& $ev '"ev":"free_brought"')
            Write-Host "   $(if ($brought) { 'OK ' } else { 'BAD' }) brought over to Gustave: $($brought.Count) times$(if ($brought) { ' (' + (($brought | ForEach-Object { "$($_.data.why), $([Math]::Round($_.data.off / 100)) m" }) -join '; ') + ')' })"
        }
        foreach ($r in @(& $ev '"ev":"fl_run"')) { Write-Host "       walk$(if ($r.data.sprint) { ' at a sprint' }): $(if ($r.data.arrived) { 'done' } else { 'did not get back' }) in $($r.data.s) s, top speed $($r.data.top_speed)" }
        if ($states) {
            $m = $states | ForEach-Object { $_.data } | Measure-Object fps -Average -Minimum
            $mod = $states | ForEach-Object { $_.data } | Measure-Object mod_ms -Average
            Write-Host "       frame rate with both heroes: $([Math]::Round($m.Average)) on average, lowest 5 seconds $($m.Minimum); the mod's share $([Math]::Round($mod.Average, 1)) ms a frame"
            $slow = ($states | ForEach-Object { $_.data } | Measure-Object slow -Sum).Sum
            Write-Host "       stutters (frames over 50 ms): $([Math]::Round($slow / $states.Count / 5, 1)) a second (build 92: 2 a second)"
        }
        if ($leader -and -not $Errand -and -not $replay) {
            $rq = @(& $ev '"ev":"coop_battle_request_received"') | Select-Object -First 1
            Write-Host "   $(if ($rq.data.started) { 'OK ' } else { 'BAD' }) she asked for a fight and it started here: $(if ($rq) { "$($rq.data.started) $($rq.data.why)" } else { 'never asked' })"
            $joinTs = @(& $ev '"ev":"tr_step",.*"do":"wait_join"') | Select-Object -First 1 | ForEach-Object { $_.ts }
            $alone = @(& $ev '"ev":"fl_smooth"' | Where-Object { $joinTs -and $_.ts -lt $joinTs } | ForEach-Object { $_.data.fps })
            if ($alone) { $m = $alone | Measure-Object -Average -Minimum; Write-Host "       frame rate alone, before that: $([Math]::Round($m.Average)) on average, lowest second $($m.Minimum)" }
        }
        $end = @(& $ev '"ev":"tr_result"')
        foreach ($r in $end) { Write-Host "   $(if ($r.data.reason -in 'explore done', 'battle started') { 'OK ' } else { 'BAD' }) the run ended: $($r.data.reason)" }
        if (-not $end) { Write-Host "   $(if ($Hands) { '    you closed the game yourself, or it stopped' } else { 'BAD the run did not reach its end' })" }
    }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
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
            foreach ($f in $changed) { $to = Join-Path $Saves $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe "saves/$f") $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $Saves $f) $to -Force }
            $now = Get-Files $Saves
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out$(if ($changed -or $extra) { " (copy kept in $safe)" })"
            if ($savesOk -and -not $changed -and -not $extra) { Remove-Item $safe -Recurse -Force }
        } catch { $savesOk = $false; Write-Host "BAD could not check the saves: $($_.Exception.Message). The copy is in $safe" }
    }
}
[IO.File]::WriteAllText((Join-Path $batch "restored.txt"), "normal build back: $back`r`nsaves as they were: $savesOk`r`n")
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host ($back -and $savesOk)
