# Enemies walking around are in the same place for both players, docs/DECISIONS.md D73. One launch, about 3 minutes, everything by itself. The game hosts, fakepeer.exe is the other player.
#   1. The hero is put near the closest enemy. The other player's game takes that enemy and walks it in circles for 14 s: it has to walk the same circles here.
#   2. The other game tells it at the level's zero point, where the game parks sleeping enemies (this took the Bourgeon away on 2027-01-01), then lets go of it: here it
#      has to stay in its place and be awake again. The hero walks up to it, and a fight has to come of it.
#   3. After the fight this game runs its enemies again.
# With -Joining 1 the game is the joining player's (Lune), the stand-in hosts and leads. About 3 minutes too:
#   1. as above, with the leader's game walking the enemy.
#   2. The leader's game keeps the enemy, which stands there after nobody. Lune waits 7 m in front of it: it has to notice her, her game takes it, it comes and catches her.
#   3. The leader's game is asked for that fight. It can't play it, so the run ends there (own-heroes.ps1 plays such a fight).
# With -Shots 1 it is about shots at targets instead (D78), about 2 minutes: a button to shoot at appears beside the hero and is hit. The other player has to hear
# of it, hits it 3 s later too, and that hit has to come here.
# Three beeps at the end, whatever happened. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Works on the copy REPEAT.sav, and puts all saves back as they were.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [int]$Joining = 0,
    [int]$Shots = 0,
    [int]$LimitSec = 900,
    [int]$SettleSec = 8,
    [int]$PauseSec = 15,
    [string]$Win64 = "",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
. (Join-Path $PSScriptRoot "second-pc/common.ps1")
. (Join-Path $PSScriptRoot "start-game.ps1")
function Beep-End { try { 1..3 | ForEach-Object { [Console]::Beep(1000, 500); Start-Sleep -Milliseconds 200 } } catch { } }   # Dan, 2027-01-01: every test
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; Beep-End; exit 1 }
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Stop-Here "open Steam first." }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Here "save and close the game first." }
if ($Work -match '\s') { Stop-Here "-Work must not contain spaces ($Work)." }
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Stop-Here "Expedition 33 was not found on this PC." }
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"   # same name as in the other test scripts: each of them puts back what another one left
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
$fakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $fakePeer) { Stop-Here "fakepeer.exe not found in $Tools" }
$peer = $null
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}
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
$script:badLines = 0
function Look($ok, $text) { if (-not $ok) { $script:badLines++ }; Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
$attack = @{ type = "attack"; combo = @("perfect", "success") }
$scenario = [ordered]@{
    name = "enemies_shared"; save = "e33coop-test/REPEAT"; close_pause = $true; wait_players = 1; launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=1234", "-e33updates=off")
    actions = @($attack); defense = @("parry"); immortal_heroes = $true
    action_delay_s = 1.0; combo_auto_success = 0; max_turns = 60; timeout_s = $LimitSec - 60; expect = @{ battle_end = "any" }
    explore = @(
        @{ do = "wait_join"; players = 1; timeout = 300 }, @{ do = "wait"; s = 5 },
        @{ do = "hero_walk"; op = "enemy"; from = 1100; max_s = 70 }, @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 11 }, @{ do = "end" })
}
$other = [ordered]@{
    player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true
    actions = @($attack); defense_turns = @(, @("parry"))
    enemy_walk = @{ near = 1500; s = 14; radius = 250; speed = 250; parks = 1.5 }
}
if ($Joining) {
    $scenario = [ordered]@{
        name = "enemies_shared_join"; join = $true; close_pause = $true; launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33join=1", "-e33freefights=1", "-e33updates=off")   # in a test launch enemies leave the joining player alone unless told otherwise
        actions = @($attack); defense = @("parry"); immortal_heroes = $true
        action_delay_s = 1.0; combo_auto_success = 0; max_turns = 60; timeout_s = $LimitSec - 60; expect = @{ battle_end = "any" }
        explore = @(
            @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 5 },
            @{ do = "hero_walk"; op = "enemy"; from = 1100; max_s = 80; catches = $true }, @{ do = "end" })
    }
    $other = [ordered]@{ enemy_walk = @{ near = 1500; s = 12.6; radius = 250; speed = 250; keep = 45 } }   # 12.6 s: twice round, back to where it stood
}
if ($Shots) {
    $scenario.name = "shots_shared"
    $scenario.explore = @(@{ do = "wait_join"; players = 1; timeout = 300 }, @{ do = "wait"; s = 5 }, @{ do = "shot_target"; s = 8; timeout = 90 }, @{ do = "end" })
    $other.Remove("enemy_walk"); $other.shoot_back = 3
}
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + $(if ($Shots) { "-shots" } else { "-enemies" }) + $(if ($Joining) { "-join" } else { "" }))
$dir = Join-Path $batch "look"
$safe = Join-Path $batch "saves"
New-Item -ItemType Directory -Force $dir | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false; $same = $false
try {
    Copy-Item $Saves $safe -Recurse
    $files = Get-Files $Saves
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    Save-Json (Join-Path $dir "scenario.json") $scenario
    Save-Json (Join-Path $dir "stand-in.json") $other
    $who = if ($Joining) { @("host", "--port", "7777", "--serve", "1", "--echo", "2", "--snapshot", "`"$(Join-Path $safe 'e33coop-test\REPEAT.sav')`"") }
           else { @("client", "--connect", "127.0.0.1:7777", "--save-out", "`"$(Join-Path $safe 'sent.sav')`"") }
    $peer = Start-Process $fakePeer -PassThru -WindowStyle Hidden -ArgumentList ($who + @("--script", "`"$(Join-Path $dir 'stand-in.json')`"", "--timeout", "$LimitSec", "--log", "`"$(Join-Path $dir 'stand-in.jsonl')`""))
    Write-Host "$(if ($Shots) { 'Shots at targets: about 2' } else { 'Enemies: about 3' }) minutes by itself, hands off. Three beeps when it is over."
    $t0 = Start-Game $SteamExe (Join-Path $dir "scenario.json") $dir $Win64 $Saves $PauseSec
    if (-not $t0) { throw "the game did not come up" }
    $shot = Get-Date; $asked = $null
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $LimitSec) {
        Start-Sleep 1
        if (((Get-Date) - $shot).TotalSeconds -ge 2) { Save-Picture $dir; $shot = Get-Date }
        if ($Joining) {   # nobody plays that fight with her: over a few seconds after she was caught
            if (-not $asked) { $now = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1; if ($now -and (Select-String -LiteralPath $now.FullName -Pattern '"ev":"coop_battle_request"' -Quiet)) { $asked = Get-Date } }
            elseif (((Get-Date) - $asked).TotalSeconds -ge 8) { Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force }
        }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $LimitSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep $SettleSec
    $res = Join-Path $dir "result.json"
    if (Test-Path $res) { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
    elseif ($asked) { Write-Host "   ended: caught, and the fight was asked for" }
    else {
        $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Look $false "no result (crash, freeze or closed by hand). Crash files copied: $($dmp.Count)"
    }
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
    if ($log) {
        $ev = { param($p, $f = $log.FullName) if (Test-Path $f) { Select-String -LiteralPath $f -Pattern "`"ev`":`"$p`"" | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { ($_ | ConvertFrom-Json).data } } }
        if ($Shots) {
            $peerLog = Join-Path $dir "stand-in.jsonl"
            $looks = @(& $ev "coop_shot_targets"); $most = if ($looks.Count) { ($looks | Measure-Object kinds -Maximum).Maximum } else { 0 }
            Look ($most -ge 1) "the mod finds the kinds of targets: $most, one look takes up to $(if ($looks.Count) { [Math]::Round(($looks | Measure-Object ms -Maximum).Maximum, 1) } else { '?' }) ms"
            $kind = @(& $ev "tr_shot_kind")
            Look ($kind.Count -eq 1) "a new kind was found once the hero had walked and stopped$(if ($kind.Count) { ': ' + [Math]::Round($kind[0].after_s - 7, 1) + ' s after the stop' })"
            Look (@(& $ev "coop_freeaim_world_hit").Count -eq 1) "a hit here was noticed once"
            Look (@(& $ev "shot_heard" $peerLog | Where-Object { $_.actor -like "freeaim:*" }).Count -eq 1) "the other player heard of it"
            Look (@(& $ev "coop_freeaim_world_replayed" | Where-Object { $_.ok }).Count -eq 1) "the other player's hit came here"
        } else {
        $sent = @(& $ev "enemy_walk" (Join-Path $dir "stand-in.jsonl")); $seen = @(& $ev "fl_enemy" | ForEach-Object { $_.is })
        if ($Joining) { $seen = @($seen | Select-Object -First 48) }   # afterwards it stands
        Look ($sent.Count -eq 1) "the other player's game took the enemy near the hero"
        $way = 0.0; for ($i = 1; $i -lt $seen.Count; $i++) { $way += [Math]::Sqrt([Math]::Pow($seen[$i].x - $seen[$i - 1].x, 2) + [Math]::Pow($seen[$i].y - $seen[$i - 1].y, 2)) }
        $m = [Math]::Round($way / 100, 1)
        Look ($m -ge 20) "it walked here as it did there: $m m (about $(if ($Joining) { 31 } else { 35 }) expected)"
        $far = if ($seen.Count) { ($seen | Measure-Object off -Maximum).Maximum } else { -1 }
        Look ($far -ge 0 -and $far -le 30) "it stayed where the mod put it: at most $far cm away"
        $fast = @($seen | Where-Object { $_.speed -gt 150 }).Count
        Look ($seen.Count -gt 0 -and $fast -ge $seen.Count * 0.7) "the game saw it walking, so that its legs move: $fast of $($seen.Count) looks"
        if ($Joining) {
            $noticed = @(& $ev "enemy_walk_noticed" (Join-Path $dir "stand-in.jsonl")); $caught = @(& $ev "fl_enemy_caught") | Select-Object -First 1
            Look ($noticed.Count -eq 1 -and $noticed[0].after_them) "the leader's game ran it, and it noticed the joining player: her game took it$(if ($noticed.Count) { ' after ' + [Math]::Round($noticed[0].s, 1) + ' s' })"
            Look (@(& $ev "coop_battle_request").Count -ge 1) "it caught her$(if ($caught) { ' ' + [Math]::Round($caught.s, 1) + ' s after she stood in front of it' + $(if ($caught.s -gt 12) { ', but only when she walked up to it' } else { ', by itself' }) })"
            Look (@(& $ev "fight_requested_again" (Join-Path $dir "stand-in.jsonl")).Count -ge 1) "the leader's game was asked for the fight"
        } else {
            $zero = @(& $ev "enemy_astray" | Where-Object { $_.player -eq 1 -and $_.x -eq 0 -and $_.y -eq 0 }).Count; $gone = @($seen | Where-Object { $_.off_me -gt 5000 }).Count
            Look ($zero -ge 1 -and $gone -eq 0) "the other game put it to sleep outside the level, and it stayed in its place here"
            Look (@(& $ev "fl_enemy_back").Count -eq 1) "the other game let go of it, and it was given back here"
            $fought = @(& $ev "fl_enemy_fought"); $left = @(& $ev "enemy_state") | Select-Object -Last 1
            $stuck = @(& $ev "fl_enemy_stuck").Count
            Look ($fought.Count -eq 1) "awake again: a fight came of it (the hero got stuck on the way $stuck times)"
            Look ($fought.Count -eq 1 -and $left -and $left.mine -ge 1) "after the fight this game runs its enemies again: $($left.mine)"
        }
        Look (@(& $ev "enemy_walk_taken" (Join-Path $dir "stand-in.jsonl")).Count -eq 0) "only one of the two games ran it at a time"
        }
    } else { Look $false "no log" }
} catch {
    $script:badLines++
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
    if ($files) {   # only what this run changed; files that it added go
        $now = Get-Files $Saves
        foreach ($f in $files.Keys) { if ($now[$f] -ne $files[$f]) { Copy-Item -LiteralPath (Join-Path $safe $f) -Destination (Join-Path $Saves $f) -Force } }
        foreach ($f in @($now.Keys | Where-Object { -not $files.ContainsKey($_) })) { Remove-Item -LiteralPath (Join-Path $Saves $f) }
        $now = Get-Files $Saves
        $same = $now.Count -eq $files.Count -and -not @($files.Keys | Where-Object { $now[$_] -ne $files[$_] }).Count
    }
}
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
$parts = @(Get-ChildItem $batch | Where-Object { $_.Name -ne "saves" } | ForEach-Object { $_.FullName })
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path $parts -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back. Your saves are as before: $same"
Write-Host "Looks that went wrong: $script:badLines"
Write-Host ($back -and $same -and $script:badLines -eq 0)
Beep-End
