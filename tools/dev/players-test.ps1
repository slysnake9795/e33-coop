# A fight with three or four players, on one PC: the game and one fakepeer.exe for each other player. By itself, hands off.
#   1. host        about 3 minutes, about 20 turns. The game hosts, two or three stand-in players join one after the other. Everybody has to get a hero of
#                  their own, play only that one and answer the hits on it, and all have to hear of the same turns. Ends after one round of everybody.
#   2. last-seat   about 3 minutes, about 17 turns. The game joins that same fight as the last player, whose stand-in recorded all it was sent, and has to see
#                  the same fight without a correction. Only when the first launch went well.
# The first stand-in dodges, the second parries, the third dodges, the host parries: so an answer that goes to the wrong hero shows.
# Three players are what the mod allows today. The fourth gets in only with -e33maxplayers=4, which the mod takes in a test launch alone.
# Three beeps at the end, whatever happened. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Works on the copy REPEAT.sav, and puts all saves back as they were.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [ValidateSet(3, 4)][int]$Players = 4,
    [int]$LimitSec = 480,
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
$peers = @()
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
# Only the lines that are looked at, since reading all of them takes long. The last one may be cut off when its program was stopped.
function Read-Events($path, $kinds) { Get-Content -LiteralPath $path -Encoding UTF8 | Where-Object { $_ -match $kinds -and $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json } }
$trouble = "coop_player_unresponsive", "coop_turn_wait_timeout", "coop_actor_wait_timeout", "coop_turn_dep_timeout", "net_invalid", "desync", "coop_error"
$gameKinds = '"ev":"(' + ((@("tr_turn", "tr_action", "coop_turn_begin", "coop_remote_action", "coop_defense_imposed", "coop_defense_local", "coop_resync") + $trouble) -join "|") + ')"'
$peerKinds = '"ev":"(recv|send)".*"type":"(Welcome|Reject|BattleStart|TurnStart|ActionCommand)"'
$party = @("Frey", "Lune", "Maelle", "Sciel")[0..($Players - 1)]
$answer = @("parry", "dodge", "parry", "dodge")   # by player
$good = @(@(1), @(2, 3), @(1), @(2, 3))           # the same as the mod writes it: 1 parried, 2 dodged, 3 dodged at the last moment
$last = $Players - 1
function New-Scenario($seat) {
    $sc = [ordered]@{
        name = "players_$Players"; save = "e33coop-test/REPEAT"; encounter = "SM_Portier*1Lancelier*1Volester*1"; close_pause = $true
        add_heroes = @($party | Where-Object { $_ -in "Maelle", "Sciel" }); party = $party
        timeout_s = $LimitSec - 60; action_delay_s = 1.0; combo_auto_success = 0; max_turns = 40
        actions = @(, @{ type = "attack"; target = 0; combo = @(, "success") }); defense_turns = @(, @(, $answer[$seat]))
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 100; break_after = 99; expect = @{ battle_end = "any" }
        done = [ordered]@{}
    }
    foreach ($h in $party) { $sc.done[$h] = 1 }   # until everybody begins a second turn
    if ($seat -eq 0) {
        $sc.wait_players = $last; $sc.done_extra = 3   # the recording must not end before the joining side is through
        $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=1234", "-e33updates=off", "-e33platescard=3")
        if ($Players -eq 4) { $sc.launch_args += "-e33maxplayers=4" }
    } else { $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off", "-e33platescard=3") }
    $sc
}
function Start-Peer($peerArgs, $log) {
    $script:peers += Start-Process $fakePeer -PassThru -WindowStyle Hidden -ArgumentList ($peerArgs + @("--timeout", "$LimitSec", "--log", "`"$log`""))
}
function Stop-Peers {   # only those of this script
    foreach ($p in $script:peers) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue; [void]$p.WaitForExit(5000) } }
    $script:peers = @()
}
# Plays one launch to its end. "$whileUp" runs once a second as long as the game is open. Gives the events of the game's log.
function Play-Launch($dir, $whileUp) {
    $t0 = Start-Game $SteamExe (Join-Path $dir "scenario.json") $dir $Win64 $Saves $PauseSec
    if (-not $t0) { throw "the game did not come up" }
    $shot = Get-Date
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $LimitSec) {
        if ($whileUp) { & $whileUp }
        Start-Sleep 1
        if (((Get-Date) - $shot).TotalSeconds -ge 3) { Save-Picture $dir; $shot = Get-Date }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $LimitSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep $SettleSec
    Stop-Peers
    $res = Join-Path $dir "result.json"
    if (Test-Path $res) { $why = (Get-Content $res -Raw | ConvertFrom-Json).reason; Look ($why -eq "everything planned was played") "ended: $why" }
    else {
        $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Look $false "no result (crash, freeze or closed by hand). Crash files copied: $($dmp.Count)"
    }
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
    if (-not $log) { throw "the game left no log" }
    $script:events = @(Read-Events $log.FullName $gameKinds)
}
function Events($name) { @($script:events | Where-Object { $_.ev -eq $name }) }
# The hits on heroes of other players: each answered by the hero's own player, in that player's way. "$seat" is the game's own place.
function Look-Hits($owner, $seat) {
    $imposed = @(Events "coop_defense_imposed")
    foreach ($p in 0..$last) {
        $spots = @($owner.Keys | Where-Object { $owner[$_] -eq $p })
        if ($p -eq $seat) {
            $hits = @(Events "coop_defense_local" | Where-Object { $spots -contains [int]$_.data.spot })
            $wrong = @()   # the game presses real keys for its own hero, and may be too late
        } else {
            $hits = @($imposed | Where-Object { $spots -contains [int]$_.data.spot })
            $wrong = @($hits | Where-Object { [int]$_.data.owner -ne $p -or -not $_.data.received -or ($p -and $good[$p] -notcontains [int]$_.data.result) })
        }
        if (-not $hits.Count) { Write-Host "   --  player $($p + 1): no enemy hit their hero this time"; continue }
        Look (-not $wrong.Count) "player $($p + 1) answered the hits on their own hero ($($answer[$p])): $($hits.Count), wrong: $($wrong.Count)"
    }
}
function Look-Trouble {
    $seen = @($script:events | Where-Object { $trouble -contains $_.ev } | Group-Object ev | ForEach-Object { "$($_.Name) $($_.Count)" })
    Look (-not $seen.Count) "nobody was waited for in vain, no message was lost, no game went its own way$(if ($seen.Count) { ': ' + ($seen -join ', ') })"
}
# Who acted on each turn. The last turn may be cut off.
function Turn-List { $t = @{}; foreach ($e in @(Events "tr_turn")) { $t[[int]$e.turn] = "$($e.data.actor)" }; $t }

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-players$Players")
$safe = Join-Path $batch "saves"
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false; $same = $false; $files = $null
try {
    Copy-Item $Saves $safe -Recurse
    $files = Get-Files $Saves
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    Write-Host "$Players players: at most two launches of about 3 minutes each, by itself, hands off. Three beeps when it is over."

    Write-Host "Launch 1: the game hosts, $last stand-in players join."
    $hostDir = Join-Path $batch "host"
    New-Item -ItemType Directory -Force $hostDir | Out-Null
    Save-Json (Join-Path $hostDir "scenario.json") (New-Scenario 0)
    foreach ($p in 1..$last) {
        Save-Json (Join-Path $hostDir "player$($p + 1).json") ([ordered]@{ player_name = "Stand-in $($p + 1)"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
            actions = @(, @{ type = "attack"; combo = @(, "success") }); defense_turns = @(, @(, $answer[$p])) })
    }
    $script:next = 1
    # The host gives the places by the order of joining: the next one only comes once the one before is in.
    Play-Launch $hostDir {
        if ($script:next -gt $last) { return }
        $before = Join-Path $hostDir "player$($script:next).jsonl"
        if ($script:next -gt 1 -and -not ((Test-Path $before) -and (Select-String -LiteralPath $before -Pattern '"type":\s?"Welcome"' -Quiet))) { return }
        $script:next++
        $f = Join-Path $hostDir "player$($script:next)"
        Start-Peer @("client", "--connect", "127.0.0.1:7777", "--script", "`"$f.json`"", "--record", "`"$f-recording.jsonl`"") "$f.jsonl"
    }
    $sent = @{}; $heard = @{}; $owner = @{}; $seats = @()
    foreach ($p in 1..$last) {
        $f = Join-Path $hostDir "player$($p + 1).jsonl"
        $all = @(if (Test-Path $f) { Read-Events $f $peerKinds })
        $got = @($all | Where-Object { $_.ev -eq "recv" } | ForEach-Object { $_.data.msg })
        $seats += @($got | Where-Object { $_.type -eq "Welcome" } | ForEach-Object { [int]$_.player_id })
        foreach ($r in @($got | Where-Object { $_.type -eq "Reject" })) { Write-Host "       player $($p + 1) was turned away: $($r.detail)" }
        $sent[$p] = @($all | Where-Object { $_.ev -eq "send" } | ForEach-Object { $_.data.msg } | Where-Object { $_.type -eq "ActionCommand" })
        $heard[$p] = @($got | Where-Object { $_.type -eq "TurnStart" } | ForEach-Object { "$($_.turn):$($_.actor)" })
        if (-not $owner.Count) { foreach ($o in @($got | Where-Object { $_.type -eq "BattleStart" -and $_.battle -ne 0 } | Select-Object -First 1 | ForEach-Object { $_.owners })) { $owner[[int]$o.spot] = [int]$o.player } }
    }
    Look ("$seats" -eq "$(1..$last)") "$Players players are in: $($seats.Count) of $last stand-ins got a place"
    Look ($owner.Count -eq $Players -and @($owner.Values | Sort-Object -Unique).Count -eq $Players) "everybody has a hero of their own: $($owner.Count) heroes, $(@($owner.Values | Sort-Object -Unique).Count) players with one"
    $turns = Turn-List
    $end = $(if ($turns.Count) { ($turns.Keys | Measure-Object -Maximum).Maximum } else { 0 })
    $acts = @(Events "coop_turn_begin" | Where-Object { [int]$_.data.actor_kind -eq 0 -and $_.turn -lt $end })
    foreach ($p in 0..$last) {
        $due = @($acts | Where-Object { $owner[[int]$_.data.actor_spot] -eq $p } | ForEach-Object { [int]$_.turn })
        $did = @(if ($p -eq 0) { Events "tr_action" | ForEach-Object { [int]$_.turn } } else { $sent[$p] | ForEach-Object { [int]$_.turn } })
        $missed = @($due | Where-Object { $did -notcontains $_ }); $extra = @($did | Where-Object { $_ -lt $end -and $due -notcontains $_ })
        Look ($due.Count -and -not $missed.Count -and -not $extra.Count) "player $($p + 1) played their own hero's turns and no others: $($due.Count) turns, missed $($missed.Count), of others $($extra.Count)"
    }
    $played = @(Events "coop_remote_action" | Where-Object { $_.turn -lt $end }).Count; $asked = @($acts | Where-Object { $owner[[int]$_.data.actor_spot] -ne 0 }).Count
    Look ($asked -and $played -eq $asked) "the other players' actions were carried out in the host's game: $played of $asked"
    $mine = @($turns.Keys | Where-Object { $_ -lt $end } | Sort-Object | ForEach-Object { "$($_):$($turns[$_])" })
    $off = @(1..$last | Where-Object { $p = $_; @($mine | Where-Object { $heard[$p] -notcontains $_ }).Count })
    Look ($mine.Count -ge 8 -and -not $off.Count) "all players heard of the same turns: $($mine.Count) turns, players who missed some: $($off.Count)"
    Look-Hits $owner 0
    Look-Trouble

    if ($script:badLines) { Write-Host "Launch 2 is left out, since the first one did not go well." }
    else {
        Write-Host "Launch 2: the game joins the same fight as player $Players."
        $dir = Join-Path $batch "last-seat"
        New-Item -ItemType Directory -Force $dir | Out-Null
        Save-Json (Join-Path $dir "scenario.json") (New-Scenario $last)
        # Without the added heroes being sent over as a menu change: the joining side adds them itself, and the file that goes with that message isn't recorded.
        $replay = Join-Path $dir "replay.jsonl"
        [IO.File]::WriteAllLines($replay, [string[]]@(Get-Content -LiteralPath (Join-Path $hostDir "player$Players-recording.jsonl") -Encoding UTF8 | Where-Object { $_.EndsWith("}") -and $_ -notmatch '"type":\s?"(BuildOffer|BuildChunk|EconomyDelta)"' }))
        Start-Peer @("host", "--port", "7777", "--replay", "`"$replay`"") (Join-Path $dir "stand-in.jsonl")
        Play-Launch $dir $null
        $there = Turn-List
        $to = $(if ($there.Count) { ($there.Keys | Measure-Object -Maximum).Maximum } else { 0 })
        $both = @($there.Keys | Where-Object { $_ -lt $to -and $turns.ContainsKey($_) } | Sort-Object); $diff = @($both | Where-Object { $there[$_] -ne $turns[$_] })
        Look ($both.Count -ge 6 -and -not $diff.Count) "the same fight from the last seat: $($both.Count) turns compared, $($diff.Count) different"
        $fix = @(Events "coop_resync"); Look (-not $fix.Count) "turns the mod had to correct: $($fix.Count)"
        foreach ($x in $fix) { Write-Host "      turn $($x.turn): $($x.data.diff | ConvertTo-Json -Compress -Depth 6)" }
        $due = @(Events "coop_turn_begin" | Where-Object { [int]$_.data.actor_kind -eq 0 -and $_.turn -lt $to -and $owner[[int]$_.data.actor_spot] -eq $last } | ForEach-Object { [int]$_.turn })
        $did = @(Events "tr_action" | Where-Object { $_.turn -lt $to } | ForEach-Object { [int]$_.turn })
        Look ($due.Count -and "$due" -eq "$did") "player $Players plays their own hero and no other: $($did.Count) turns of $($due.Count)"
        Look-Hits $owner $last
        Look-Trouble
    }
} catch {
    $script:badLines++
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-Peers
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
