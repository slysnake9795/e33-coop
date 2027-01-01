# Heroes who change hands during a fight, docs/DECISIONS.md D54. Everything by itself, three launches:
#   host     the game hosts and leads a team of Gustave alone, fakepeer.exe is the second player without a hero. Lune is in the fight but not in the team, as when the
#            story brings her in: she has to go to the second player. Then the host opens the menu of F5 in the fight and gives Gustave away, later Lune to itself.
#   client   the game joins that recorded fight: every hero must have the same player at the same turn there, and nothing may need a correction.
#   script   the game's own fight SM_EvequeLuneScript*1 with Gustave alone: shows whether and when Lune comes into it, and who gets her.
#   late     only with -Stages late, one short launch: the fight of 2027-01-01 in which one player had nobody (D66). Gustave alone in the team is given to the second player
#            with F5, Lune is noted as that player's too and joins the team right before the fight. Lune has to go to the host, Gustave has to stay. Six turns.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [string]$Stages = "host,client,script",
    [int]$LimitSec = 600,
    [int]$SettleSec = 8,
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
$keep = "$dll.before-hero-fight-test"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
$fakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $fakePeer) { Write-Host "STOP: fakepeer.exe not found in $Tools"; exit 1 }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

function Stop-Peer {
    @(Get-Process "fakepeer" -ErrorAction SilentlyContinue) | ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue }
    for ($i = 0; $i -lt 20 -and (Get-Process "fakepeer" -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 }
}
# Windows can keep a file locked for a moment after its program has been stopped. A line cut off by the stop is left out.
function Read-Lines($path) {
    for ($i = 1; ; $i++) {
        try {
            $fs = New-Object IO.FileStream($path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
            try { $text = (New-Object IO.StreamReader($fs)).ReadToEnd() } finally { $fs.Dispose() }
            return $text.Split("`n") | ForEach-Object { $_.TrimEnd("`r") } | Where-Object { $_.EndsWith("}") }
        } catch { if ($i -ge 20) { throw }; Start-Sleep -Milliseconds 500 }
    }
}
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Save-Picture($dir) {
    try {
        $png = Join-Path $dir "tmp.png"
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        if ($img.Width -gt 1280) {   # smaller zip
            $small = New-Object System.Drawing.Bitmap($img, 1280, [int](1280 * $img.Height / $img.Width))
            $img.Dispose(); $img = $small
        }
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}
function Say($ok, $text) { Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
$learn = @{ hero = "Frey"; skill = "/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_PerfectBreak.DA_Skill_Gustave_PerfectBreak" }   # any: the runner only sets the team when it also prepares something
$defPlan = @(@("parry"), @("fail"), @("dodge"))
function Acts($gustave) { @($gustave, "Lune" | ForEach-Object { @{ hero = $_; type = "attack"; combo = @("perfect", "success") } }) }   # fakepeer.exe knows Gustave as Noah
function New-Scenario($stage) {
    $sc = [ordered]@{
        name = "herofight_$stage"; save = "e33coop-test/REPEAT"; party = @("Frey"); learn = @(, $learn); encounter = "SM_Lancelier*2"; arena = "nearest"
        actions = (Acts "Frey"); defense_turns = $defPlan; immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 4; break_after = 99
        close_pause = $true; action_delay_s = 1.5; combo_auto_success = 0; timeout_s = $LimitSec - 60; max_turns = 14; expect = @{ battle_end = "any" }
    }
    if ($stage -eq "client") { $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off"); return $sc }
    $sc.wait_players = 1; $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=1234", "-e33updates=off", "-e33rules=extra=off")
    if ($stage -eq "late") { $sc.party = @("Frey", "Lune"); $sc.late_hero = $true; $sc.max_turns = 6; return $sc }
    if ($stage -eq "host") {
        $sc.battle_party = @("Frey", "Lune"); $sc.max_turns = 17   # goes further, so that the recording never ends first
        $sc.gives = @(@{ turn = 4; keys = "open,right" }, @{ turn = 6; keys = "open" }, @{ turn = 8; keys = "open,down,right" }, @{ turn = 10; keys = "open" })   # stays open for a turn or two, for the pictures
    } else { $sc.encounter = "SM_EvequeLuneScript*1"; $sc.heal_enemies = $false; $sc.enemy_hp_x = 1; $sc.max_turns = 25 }
    $sc
}

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-herofight")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$who = @{}
$back = $false
$script:badLines = 0
function Look($ok, $text) { if (-not $ok) { $script:badLines++ }; Say $ok $text }
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        New-Item -ItemType Directory -Force $dir | Out-Null
        $rec = Join-Path $batch "host\recording.jsonl"
        if ($stage -eq "client" -and -not (Test-Path $rec)) { Look $false "'client' skipped: no recording from the first fight."; continue }
        Stop-Peer
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario (New-Scenario $stage)
        if ($stage -eq "client") {
            $replay = Join-Path $dir "replay.jsonl"
            [IO.File]::WriteAllLines($replay, [string[]]@(Read-Lines $rec | Where-Object { $_ -notmatch '"type":\s?"(BuildOffer|BuildChunk|EconomyDelta)"' }))
            $peerArgs = @("host", "--port", "7777", "--replay", $replay)
        } else {
            $script = Join-Path $dir "fakeclient.json"
            Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); actions = (Acts "Noah"); defense_turns = $defPlan })
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", (Join-Path $dir "recording.jsonl"))
        }
        $peerArgs += @("--timeout", "$LimitSec", "--log", (Join-Path $dir "fakepeer.jsonl"))
        if ($stage -eq "client") { Start-Process $fakePeer -ArgumentList $peerArgs -WindowStyle Hidden }
        Write-Host "Fight '$stage': by itself, hands off."
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { Look $false "the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
        $joined = $stage -eq "client"
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $LimitSec) {
            Start-Sleep 1
            # The second player comes once the team is Gustave alone: before that, the save's own team would already have given Lune away.
            if (-not $joined) {
                $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
                if ($log -and (Select-String -Path $log.FullName -Pattern '"ev":"tr_party"' -Quiet)) { Start-Process $fakePeer -ArgumentList $peerArgs -WindowStyle Hidden; $joined = $true }
            }
            if (((Get-Date) - $shot).TotalSeconds -ge 4) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $LimitSec s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        $res = Join-Path $dir "result.json"
        if (Test-Path $res) { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
        else {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Look $false "no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
        }
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if (-not $log) { Look $false "no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        $turns = @(& $ev '"ev":"coop_turn_begin"')
        $who[$stage] = @{}
        foreach ($t in $turns) { $who[$stage][[int]$t.turn] = "$($t.data.actor_kind) $($t.data.actor_spot), $($t.data.owners)" }
        $new1 = @(& $ev '"ev":"coop_hero_joined_fight"' | Where-Object { $_.data.hero -eq "Lune" })
        if ($stage -eq "script") {   # nothing expected yet: what the game does here is the question
            $seen = @($turns | Where-Object { "$($_.data.owners)".Split(",").Count -gt 1 })
            Write-Host "   $($turns.Count) turns, Lune $(if ($new1) { "came in for turn $([int]$new1[0].turn + 1) and went to player $($new1[0].data.player)" } elseif ($seen) { "was there" } else { "never came" })"
            Look ($turns.Count -ge 1) "the fight started"
            continue
        }
        if ($stage -eq "late") {
            $f5 = @(& $ev '"ev":"tr_give"'); Look ($f5.Count -eq 2 -and -not @($f5 | Where-Object { $_.data.keys -like "*-*" }).Count) "Gustave was given away with F5 before the fight"
            $shared = @(& $ev '"ev":"coop_hero_shared"')
            Look ($shared.Count -eq 1 -and $shared[0].data.hero -eq "Lune" -and $shared[0].data.player -eq 0) "at the fight's start Lune went to the player without a hero"
            $first = if ($turns) { "$($turns[0].data.owners)" } else { "no turn" }
            $of = @($first.Split(",") | ForEach-Object { $_.Split("=")[-1] } | Sort-Object)
            Look ("$of" -eq "0 1") "each player has one hero from turn 1 on (place=player: $first)"
            Look ($turns.Count -ge 5 -and -not @($turns | Where-Object { "$($_.data.owners)" -ne $first }).Count) "it stays that way, and nobody's turn got stuck ($($turns.Count) turns)"
            continue
        }
        if ($stage -eq "host") {
            Look ($new1.Count -eq 1 -and $new1[0].data.player -eq 1) "Lune, new in this fight, went to the second player"
            $gave = @(& $ev '"ev":"tr_give"'); Look ($gave.Count -eq 4 -and -not @($gave | Where-Object { $_.data.keys -like "*-*" }).Count) "the menu of F5 opened in the fight and took every key ($(@($gave | ForEach-Object { $_.data.keys.Trim() }) -join '; '))"
        } else {
            $fix = @(& $ev '"ev":"coop_resync"'); Look (-not $fix) "turns the mod had to correct: $($fix.Count)"
            foreach ($f in $fix) { Write-Host "      turn $($f.turn): $($f.data.diff | ConvertTo-Json -Compress -Depth 6)" }
        }
        $own = @($turns | Sort-Object { [int]$_.turn } | ForEach-Object { $_.data.owners })
        $change = @(for ($i = 1; $i -lt $own.Count; $i++) { if ($own[$i] -ne $own[$i - 1]) { "turn $($i + 1): $($own[$i])" } })
        Look ($change.Count -eq 2) "heroes changed hands twice, and the fight went on ($($own.Count) turns; first $($own[0]); $($change -join '; '))"
        Look ($own.Count -ge 13) "nobody's turn got stuck"
        if ($stage -eq "client") {
            $x = $who.host; $y = $who.client
            $both = @($x.Keys | Where-Object { $y.ContainsKey($_) } | Sort-Object); $diff = @($both | Where-Object { $x[$_] -ne $y[$_] })
            Look ($both.Count -ge 13 -and -not $diff) "both sides compared: $($both.Count) turns, $($diff.Count) with another hero's turn or another player"
            foreach ($t in $diff) { Write-Host "      turn ${t}, host: $($x[$t]) | client: $($y[$t])" }
        }
    }
} catch {
    $script:badLines++
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-Peer
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
}
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host "Looks that went wrong: $script:badLines"
Write-Host ($back -and $script:badLines -eq 0)
