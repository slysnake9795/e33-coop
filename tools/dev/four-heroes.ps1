# Four heroes in a co-op fight, tested on one PC: heroes 1 and 3 (Gustave, Maelle) for the host, 2 and 4 (Lune, Sciel) for the joining player.
# Maelle and Sciel are added in memory to a COPY of the test save (REPEAT.sav).
#   powershell -ExecutionPolicy Bypass -File four-heroes.ps1 -Build "...\build-42" -Tools "...\tools-42"
# Two launches of the same fight:
#   host:   the game hosts; fakepeer.exe plays Lune and Sciel and records everything the host sends
#   client: the game joins that recorded fight, so it plays Lune and Sciel. Both sides must see the same fight, turn by turn
# Every second enemy turn, an enemy that picks its target at random picks Sciel. Same dodges, parries and misses on both sides.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Takes a picture of the game window every few seconds. Close the game first; Steam open.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe (CI artifact e33coop-tools)
    [string]$Stages = "host,client",
    [string]$Reuse = "",       # folder of an earlier run whose host launch finished: only the joining side is played
    [string]$Encounter = "SM_Portier*1Lancelier*1Volester*1",
    [int]$MaxTurns = 30,
    [int]$Seed = 1234,
    [int]$TimeoutSec = 600,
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
$keep = "$dll.before-four-heroes"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
$fakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $fakePeer) { Write-Host "STOP: fakepeer.exe not found in $Tools"; exit 1 }

# A stand-in player left by a run that stopped halfway keeps the port and its files.
function Stop-Peer {
    $left = @(Get-Process "fakepeer" -ErrorAction SilentlyContinue)
    foreach ($p in $left) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    for ($i = 0; $i -lt 20 -and (Get-Process "fakepeer" -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 }
}
# Windows can keep a file locked for a moment after its program has been stopped.
function Read-Lines($path) {
    for ($i = 1; ; $i++) {
        try {
            $fs = New-Object IO.FileStream($path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
            try { $text = (New-Object IO.StreamReader($fs)).ReadToEnd() } finally { $fs.Dispose() }
            return $text.Split("`n") | ForEach-Object { $_.TrimEnd("`r") } | Where-Object { $_.EndsWith("}") }   # a line cut off by the stop is left out
        } catch { if ($i -ge 20) { throw }; Start-Sleep -Milliseconds 500 }
    }
}
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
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

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-four")
if ($Reuse) {
    $Reuse = $Reuse.TrimEnd("\")
    if (-not (Test-Path (Join-Path $Reuse "host\recording.jsonl"))) { Write-Host "STOP: no finished host launch in $Reuse"; exit 1 }
    $batch = $Reuse
}
New-Item -ItemType Directory -Force $batch | Out-Null
$peer = $null
$fight = @{}   # launch -> turn -> what happened
$party = @("Frey", "Lune", "Maelle", "Sciel")
# One plan per enemy turn. Sciel is the target on every second one, so she goes through all five too.
$defPlan = @(@("dodge"), @("parry"), @("parry"), @("dodge", "parry"), @("fail"))
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        $isHost = $stage -eq "host"
        $old = $Reuse -and $isHost   # already played: only read again, for the comparison
        if (-not $old -and (Test-Path $dir)) { Remove-Item $dir -Recurse -Force }
        New-Item -ItemType Directory -Force $dir | Out-Null
        $rec = Join-Path $batch "host\recording.jsonl"
        if (-not $isHost -and -not (Test-Path $rec)) { Write-Host "Launch '$stage' skipped: no recording from the host's launch."; continue }
        Stop-Peer
        $sc = [ordered]@{
            name = "four_heroes_$stage"; save = "e33coop-test/REPEAT"; encounter = $Encounter
            add_heroes = @("Maelle", "Sciel"); party = $party; target_hero = "Sciel"
            timeout_s = ($TimeoutSec - 60); action_delay_s = 1.5; combo_auto_success = 0
            actions = @(@{ type = "attack"; target = 0 }); defense_turns = $defPlan
            immortal_heroes = $true; heal_enemies = $true; enemy_hp_x = 100; hero_hp = 99999
            expect = @{ battle_end = "any" }
        }
        if ($isHost) {
            # The host goes further than the joining player, so that the recording never ends first.
            $sc.max_turns = $MaxTurns + 3; $sc.wait_players = 1
            $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off")
            $script = Join-Path $dir "fakeclient.json"
            if (-not $old) { Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
                actions = @(@{ type = "attack" }); defense_turns = $defPlan }) }
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $rec)
        } else {
            $sc.max_turns = $MaxTurns
            $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off")
            # Without the two added heroes being sent over as a menu change: the joining side adds them itself, and the
            # recording does not hold the file that would go with that message.
            $replay = Join-Path $dir "replay.jsonl"
            [IO.File]::WriteAllLines($replay, [string[]]@(Read-Lines $rec | Where-Object { $_ -notmatch '"type":\s?"(BuildOffer|BuildChunk|EconomyDelta)"' }))
            $peerArgs = @("host", "--port", "7777", "--replay", $replay)
        }
        $peerArgs += @("--timeout", "$TimeoutSec", "--log", (Join-Path $dir "fakepeer.jsonl"))
        $log = $null
        if (-not $old) {
            $scenario = Join-Path $dir "scenario.json"
            Save-Json $scenario $sc
            if (-not $isHost) { $peer = Start-Process $fakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
            Write-Host "Launch '$stage': starting the game. Hands off until it closes by itself."
            & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
            $t0 = Get-Date
            $game = $null
            while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
            if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
            if ($isHost) { $peer = Start-Process $fakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
            $log = $null; $started = $false
            while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) {
                Start-Sleep $PictureEvery
                if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
                if ($log -and -not $started) { try { $started = Select-String -Path $log.FullName -Pattern '"ev":"(battle_trigger|tr_turn)"' -Quiet } catch { } }
                if ($started) { Save-Picture $dir }
            }
            if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
            Start-Sleep 8   # let Steam notice that the game has closed, and the stand-in player finish its file
            $res = Join-Path $dir "result.json"
            if (-not (Test-Path $res)) {
                $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
                $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
                Write-Host "   no result written (crash, freeze or timeout). Crash files copied: $($dmp.Count)"
            } else { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
        } else { Write-Host "Launch 'host' from the earlier run, not played again:" }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if (-not $log) { Write-Host "   BAD no log"; continue }
        Select-String -Path $log.FullName -Pattern '"ev":"story_hero_added"' | ForEach-Object { $e = $_.Line | ConvertFrom-Json; Write-Host "   added $($e.data.hero): level $($e.data.level), $($e.data.hp) HP, weapon $($e.data.weapon)" }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line | ConvertFrom-Json }) }
        & $ev '"ev":"four_limit"' | ForEach-Object { Write-Host "   $(if ($_.data.found -eq 2) { 'OK ' } else { 'BAD' }) limit of three found and raised: $($_.data.what)" }
        $refused = @(& $ev '"ev":"coop_defense_verdict_mismatch"')
        Write-Host "   $(if ($refused) { 'BAD' } else { 'OK ' }) dodges and parries of the other player that did not count here: $($refused.Count)$(if ($refused) { ' (turn ' + (@($refused | ForEach-Object { $_.turn }) -join ', ') + ')' })"
        $turns = @(& $ev '"ev":"tr_turn"')
        $in = @(); if ($turns) { $in = @($turns[0].data.state.players) }
        Write-Host "   $(if ($in.Count -eq 4) { 'OK ' } else { 'BAD' }) $($in.Count) of 4 heroes in the fight, $($turns.Count) turns"
        $mine = @(& $ev '"ev":"tr_action"' | ForEach-Object { $_.turn })
        foreach ($h in $in) {
            $all = @($turns | Where-Object { $_.data.actor -eq $h.name })
            $here = @($all | Where-Object { $mine -contains $_.turn }).Count
            $byHost = $h.name -match "Noah|Maelle"
            $good = $all.Count -and $(if ($byHost -eq $isHost) { $here -ge $all.Count - 1 } else { $here -eq 0 })
            Write-Host "   $(if ($good) { 'OK ' } else { 'BAD' }) $($h.name): $($all.Count) turns, $here of them played by this game ($(if ($byHost) { 'host' } else { 'joining player' })'s hero)"
        }
        $def = @(& $ev '"ev":"coop_defense_(local|imposed)"')
        $aimed = @(& $ev '"ev":"tr_target"' | ForEach-Object { $_.turn })
        $alone = @($def | Where-Object { $_.data.spot -eq 3 -and $aimed -contains $_.turn })
        Write-Host "   $(if ($alone) { 'OK ' } else { 'BAD' }) hits on Sciel alone: $(@($alone | Where-Object { $_.data.result -eq 1 }).Count) parried, $(@($alone | Where-Object { $_.data.result -ge 2 }).Count) dodged, $(@($alone | Where-Object { $_.data.result -eq 0 }).Count) taken"
        $team = @(& $ev '"ev":"four_shot"' | Where-Object { $_.data.team_frames -gt 0 })
        $out = @($team | Where-Object { $_.data.need -gt 1.01 })
        $left = @($out | Where-Object { $_.data.need -gt $_.data.wider + 0.02 })
        Write-Host "   enemy attack cameras that show the team: $($team.Count), $($out.Count) of them left Sciel out and were opened wider, $($left.Count) still leave her out"
        foreach ($c in @(& $ev '"ev":"four_counter"')) { Write-Host "   $(if ($c.data.attached) { 'OK ' } else { 'BAD' }) group counter: $($c.data.hero) placed next to $($c.data.next_to)" }
        if (-not (Select-String -Path $log.FullName -Pattern '"ev":"four_counter"' -Quiet)) { Write-Host "   BAD no group counter with all four seen" }
        $away = @(& $ev '"ev":"four_counter_back"')
        if ($away) { $far = @($away | Where-Object { $_.data.off -gt 100 -or $_.data.held }); Write-Host "   $(if ($far) { 'BAD' } else { 'OK ' }) after it, heroes back at their own place: $($away.Count - $far.Count) of $($away.Count)" }
        $fixes = @(& $ev '"ev":"coop_resync"')
        Write-Host "   turns the mod had to correct: $($fixes.Count)$(if ($fixes) { ' (turn ' + (@($fixes | ForEach-Object { $_.turn }) -join ', ') + ')' })"
        $lost = @(& $ev '"ev":"tr_enemy_heal"')
        $fight[$stage] = @{}
        foreach ($t in $turns) {
            if ($t.turn -gt $MaxTurns) { continue }
            $d = @($def | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { "$($_.data.spot):$($_.data.hit):$($_.data.result)" } | Sort-Object -Unique) -join " "
            $l = @($lost | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { "$($_.data.spot):$([math]::Round([double]$_.data.lost, 1))" } | Sort-Object -Unique) -join " "
            $fight[$stage][[int]$t.turn] = "$($t.data.actor) | defenses $d | enemies lost $l"
        }
    }
    if ($fight["host"] -and $fight["client"]) {
        $both = @($fight["host"].Keys | Where-Object { $fight["client"].ContainsKey($_) } | Sort-Object)
        $diff = @($both | Where-Object { $fight["host"][$_] -ne $fight["client"][$_] })
        Write-Host "$(if ($both.Count -ge $MaxTurns - 1 -and -not $diff) { 'OK ' } else { 'BAD' }) both sides compared: $($both.Count) turns, $($diff.Count) different"
        foreach ($t in $diff) { Write-Host "   turn ${t}, host:   $($fight['host'][$t])"; Write-Host "   turn ${t}, client: $($fight['client'][$t])" }
    }
} catch {
    # The logs so far are still worth reading: say what broke, then zip them as usual.
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-Peer
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    Copy-Item $keep $dll -Force
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back) { Remove-Item $keep }
}
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
