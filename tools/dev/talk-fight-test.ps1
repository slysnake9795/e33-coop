# Talks that go into a fight, for two (D57), on one PC, nothing to press (about 5 minutes for each launch):
#   powershell -ExecutionPolicy Bypass -File talk-fight-test.ps1 -Build "...\build-NN" -Tools "...\tools"
# A stand-in (fakepeer.exe) is the other player in Lumiere, from the save that this PC's log folder kept of the evening of 2026-12-31:
#   play    the game hosts, has Gustave, leads the flower talk (with the game's auto-play for a while) and the one with Maelle, and fights the duel. The stand-in watches.
#   watch   the game hosts and watches, like Dan that evening: the stand-in has Gustave, turns the pages, answers, reads the cards and fights the duel.
#   join    the game joins the recording of "play" and watches: every line, the answer and every turn have to come out the same.
#   duel    only if the talk of "watch" got stuck: the same duel without the talk.
#   victory like "watch", and nobody presses anything on the victory screen (D59): it has to stay until the stand-in's talk goes on, and then close by itself.
#   play2   Maelle's other answer: another fight, without the tutorial.
# The cutscenes up to the beach, one leading to the next (D60), started by the game actions that the story uses:
#   chain   the game hosts, both skip every cutscene, and the stand-in is in the next one 0.1 s before the game: what left Dan in front of a black picture.
#   lost    the stand-in leads and begins the Gommage elsewhere: the game has to come after it. Then it is in a talk that the game can't come to: the game goes on.
#   film    the movie before the beach: paused by her, skipped by both, then the next area at once. The joining PC crashed there on 2026-12-31. Three times; the last time the stand-in is suddenly gone (about 5 minutes).
#   body    Spring Meadows with Gustave and Lune: her body is destroyed by the game three times, thrown away at once, after 6 s and after 14 s, and then comes the cutscene after which the host crashed on 2026-12-31 (D61, about 3 minutes).
#   whole   like "chain", but every cutscene is watched to its end (about 20 minutes).
# The saves and the installed build are put back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [string]$Stages = "watch,play,join,play2",
    [int]$TimeoutSec = 480,
    [string]$Win64 = "",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
. (Join-Path $PSScriptRoot "second-pc/common.ps1")
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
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
$FakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $FakePeer) { Stop-Here "fakepeer.exe not found in $Tools" }
$start = Join-Path $Win64 "ue4ss\Mods\E33Coop\logs\20261231-155939\snapshot.sav"   # Gustave can walk, the talks are still to come
$meadow = Join-Path $Saves "e33coop-test\REPEAT.sav"   # Gustave and Lune in Spring Meadows
foreach ($f in @($dll, $new, $Saves, $start) + @(if ($Stages.Split(",") -contains "body") { $meadow })) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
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
function Say($ok, $text) { $line = "$(if ($ok) { 'OK ' } else { $script:good = $false; 'BAD' }) $text"; Write-Host "   $line"; Add-Content (Join-Path $batch "results.txt") $line }
function Note($text) { Write-Host "   $text"; Add-Content (Join-Path $batch "results.txt") $text }
function Stop-All {
    foreach ($p in $script:peers) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
    $script:peers = @()
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Process -Name $proc -Force; Start-Sleep 6 }   # let Steam notice
}
function Get-Events($file, $names) {
    if (-not (Test-Path $file)) { return @() }
    @(Select-String -LiteralPath $file -Pattern "`"ev`":`"($names)`"" | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json })
}
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
$level = "Level_Lumiere_Main_V2"
$zone = "/Game/Levels/Lumiere/$level/_Generated_/156HEMH2V8YOPOJ3BEBXEZA9W.${level}:PersistentLevel.BP_GameActionTriggerZone_C_UAID_581122C6E7A5400A02_1306934710"
$duelTalk = @{ do = "scene"; sequence = "/Game/Levels/Lumiere/$level.${level}:PersistentLevel.BP_Dialogue_Gardens_Maelle_FirstDuel_C_2147463404"; zone = $zone
    action = "/Game/Levels/Lumiere/GameActions/ACT01/DA_GA_MULTI_MaelleIntro_5.DA_GA_MULTI_MaelleIntro_5" }
$dialogue = "/Game/Gameplay/DialogueSystem/BP_DialogueSystemComponent.BP_DialogueSystemComponent_C"
$attack = @{ type = "attack"; combo = @("success", "success") }
$defense = @(@("dodge"), @("parry"))
# The hero is put down twice: the ground may still be loading the first time.
function Go-To([double[]]$at, $yaw = -90) { @{ do = "teleport"; pos = $at; yaw = $yaw }; @{ do = "wait"; s = 3 }; @{ do = "teleport"; pos = $at; yaw = $yaw }; @{ do = "wait"; s = 3 } }
function Get-Explore($r) {
    if ($r.name -eq "duel") { return @(@{ do = "wait_join"; players = 1; timeout = 300 }, @{ do = "wait"; s = 5 }, @{ do = "reassign"; index = 0 }, @{ do = "wait"; s = 5 }, @{ do = "trigger"; players = 1; timeout = 90 }, @{ do = "wait"; s = 5 }, @{ do = "end" }) }
    if ($r.client) { return @(@{ do = "wait"; until = "joins_completed"; is = ">=1"; timeout = 300 }, @{ do = "battle"; talk = "watch"; timeout = 420 }, @{ do = "talk"; watch = $true; every_s = 4; timeout = 60; soft = $true }, @{ do = "wait"; s = 5 }, @{ do = "end" }) }
    @{ do = "wait_join"; players = 1; timeout = 300 }; @{ do = "wait"; s = 5 }
    if (-not $r.watches) {   # Maelle's talk only starts after the one with the flowers; in "watch" the stand-in starts it
        Go-To 15561, 632, 7300 180
        @{ do = "interact"; actor = "BP_NPC_Dialogue_Empty_Gardens_GustaveFlower_C" }
        @{ do = "talk"; space_at = 3; timeout = 150 }; @{ do = "choose"; index = 0; timeout = 60 }; @{ do = "talk"; timeout = 12; soft = $true }; @{ do = "wait_dialogue_end"; timeout = 60 }; @{ do = "wait"; s = 4 }
    }
    Go-To 15983, 75, 7340; Go-To 11559, -5778, 7330; Go-To 10192, -12422, 7840; Go-To 9300, -19687, 8360; Go-To 10900, -28750, 8660
    if ($r.hers) { @{ do = "reassign"; index = 0 }; @{ do = "battle"; talk = "watch"; timeout = 240 }; @{ do = "talk"; watch = $true; every_s = 4; timeout = 60; soft = $true } }
    else {
        @{ do = "move"; dir = @(0, -1); s = 5 }
        @{ do = "talk"; timeout = 150 }; @{ do = "choose"; index = $(if ($r.name -eq "play2") { 1 } else { 0 }); timeout = 60 }
        @{ do = "battle"; talk = "next"; timeout = 90 }; @{ do = "talk"; timeout = 60; soft = $true }
    }
    @{ do = "wait"; s = 5 }; @{ do = "end" }
}
# The stand-in with Gustave. It turns as many pages as the game had in "play".
$cardSteps = @(@{ wait = "turn"; n = 1; after_s = 1.6; do = "pause" }, @{ after_s = 4.4; do = "resume" }, @{ after_s = 0.9; do = "pause" }, @{ after_s = 4; do = "resume" })   # reads two cards, as that evening; the later ones it closes at once
function Get-Steps($lines, $stays) {
    @{ wait = "leads"; after_s = 3; do = "stand"; at = @(11012, -29171, 8644); level = $level }
    $talk = $duelTalk.Clone(); $talk.after_s = 4; $talk
    @{ do = "narrative" }
    @{ wait = "talk"; after_s = 0.3; do = "line"; n = 1 }
    for ($n = 2; $n -le $lines; $n++) { @{ after_s = 1.8; do = "line"; n = $n } }
    @{ after_s = 1.8; do = "question"; n = 1 }
    @{ wait = "question"; n = 1; after_s = 1.5; do = "choose"; index = 0 }
    @{ after_s = 0.5; do = "line"; n = 255 }
    $cardSteps
    if ($stays) { @{ wait = "fight_over"; after_s = 14; do = "line"; n = $lines + 2 } }   # she is out of the fight and goes on with the talk
    @{ wait = "fight_over"; after_s = 8; do = "line"; n = 255 }; @{ after_s = 8; do = "line"; n = 255 }
    @{ after_s = 8; do = "narrative_over" }
}
function Get-Sequence($folder, $name) { "/Game/Cinematics/$folder/$name.$name" }
$gommage = @((Get-Sequence "Lumiere/Act01/TheGommage" "MCS_TheGommage_P1"), (Get-Sequence "Lumiere/Act01/TheGommage" "MCS_TheGommageP2_PreRender"), (Get-Sequence "Lumiere/Act01/ExpeditionFestival" "MCS_TheExpeditionFestival"))
$departure = @((Get-Sequence "Lumiere/Act01/TheDeparture" "MCS_TheDeparture_V2_Prerender"), (Get-Sequence "DarkShores/TheEndOfExpedition33" "MCS_TheEndOfExpedition33"))
$flower = @(Get-Sequence "Lumiere/Act01/MyFlower" "MCS_MyFlower_P2")
$actions = "/Game/Levels/Lumiere/GameActions"
$luminizer = Get-Sequence "SpringMeadow/LuminizerIntro" "MCS_LuminizerIntro"
$toGommage = "$actions/ACT01/DA_GA_SQT_TheGommage.DA_GA_SQT_TheGommage"
function Get-SceneSteps($r) {
    $skip = if ($r.name -eq "whole") { @{} } else { @{ skip_s = 8 } }
    @{ do = "wait_join"; players = 1; timeout = 300 }; @{ do = "wait"; s = 5 }
    if ($r.name -eq "lost") { return @(@{ do = "reassign"; index = 0 }; (@{ do = "scenes"; least = 1; calm_s = 15; timeout = 500 } + $skip); @{ do = "stays_free"; s = 45; timeout = 90 }; @{ do = "end" }) }
    if ($r.name -eq "body") {
        @{ do = "wait"; until = "own_heroes_taken"; is = ">=1"; timeout = 60; soft = $true }; @{ do = "wait"; s = 3 }
        foreach ($s in 0, 6, 14) { @{ do = "lose_body"; hero = "Lune"; gc_after = $s; timeout = 60 } }
        @{ do = "game_action"; path = "/Game/Cinematics/SpringMeadow/LuminizerIntro/DA_GA_CIN_LuminizerIntro.DA_GA_CIN_LuminizerIntro"; timeout = 30 }; (@{ do = "scenes"; least = 1; calm_s = 8; timeout = 120; soft = $true } + $skip)
        return @(@{ do = "wait"; s = 8 }, @{ do = "lose_body"; hero = "Lune" }, @{ do = "end" })
    }
    if ($r.name -eq "film") { 
        $once = @{ do = "game_action"; path = "$actions/ACT01/DA_GA_SQT_TheDeparture.DA_GA_SQT_TheDeparture"; timeout = 30 }, (@{ do = "scenes"; least = 1; calm_s = 8; timeout = 200 } + $skip)
        $back = @{ do = "change_map"; level = $level }, @{ do = "wait"; s = 5 }, @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 5 }
        return @($once + $back + $once + $back + $once + @(@{ do = "message_box"; s = 6 }, @{ do = "wait"; s = 2 }, @{ do = "end" }))
    }
    foreach ($a in "$actions/DA_SEQ_MyFlower_P2.DA_SEQ_MyFlower_P2", $toGommage, "$actions/ACT01/DA_GA_SQT_TheDeparture.DA_GA_SQT_TheDeparture") { @{ do = "game_action"; path = $a; timeout = 30 }; (@{ do = "scenes"; least = 1; calm_s = 12; timeout = 1500 } + $skip) }
    @{ do = "end" }
}
function Get-SceneStandIn($r) {
    $w = [ordered]@{ talk_along = @{ line_s = 0.3; question_s = 1 }; scene_along = @{ list = @($gommage + $departure); ahead = $true; late = @{ $gommage[1] = 5 } } }   # her PC takes 5 s for the finished film: yours has to stand still that long
    if ($r.name -ne "whole") { $w.scene_along.skip_s = 6 }
    if ($r.name -eq "film") { $w.scene_along.list = $departure; $w.scene_along.ahead = $false; $w.scene_along.skip_s = 5; $w.scene_along.late = @{}; $w.scene_along.stop = @{ $departure[0] = 2.9 }; $w.scene_along.quit = @{ scene = $departure[0]; n = 3; after_s = 4.5 } }   # the third time she is gone before she skips
    if ($r.name -eq "body") { $w.scene_along.list = @($luminizer); $w.scene_along.ahead = $false; $w.scene_along.late = @{}; $w.own_hero = @{ hero = "Lune"; behind_s = 0.6; circle = 250 } }
    if ($r.name -eq "lost") {
        $w.scene_along.list = $gommage
        $w.steps = @(@{ wait = "leads"; after_s = 5; do = "go"; sequence = $gommage[0]; action = $toGommage },
            @{ wait = "scenes_over"; after_s = 20; do = "scene"; sequence = "/Game/Levels/Lumiere/$level.${level}:PersistentLevel.BP_Dialogue_Nowhere_C_1" }, @{ do = "narrative" }, @{ after_s = 90; do = "narrative_over" })
    }
    $w
}
function Test-Scenes($r, $log, $peerLog) {
    $here = @(Get-Events $log "coop_scene_here"); $done = @(Get-Events $log "coop_sequence_finished"); $look = @(Get-Events $log "tr_scenes")
    $names = @($here | ForEach-Object { ($_.data.scene -split "\.")[-1] })
    Note "cutscenes: $($names -join ', ')"
    $want = @(if ($r.name -eq "lost") { $gommage } elseif ($r.name -eq "film") { $departure } else { $flower + $gommage + $departure })
    foreach ($w in $want) { $n = ($w -split "\.")[-1]; Say ($names -contains $n) "$n came" }
    Say ($here.Count -eq $done.Count -and $here.Count -gt 0) "every one of them ended: $($here.Count) and $($done.Count)"
    # From the end of one cutscene to the next that the stand-in was in already: that time is black.
    $black = @(foreach ($d in $done) { $to = @($here | Where-Object { $_.ts -gt $d.ts })[0]; if ($to -and $gommage[1..2] -contains $to.data.scene) { $to.ts - $d.ts } })
    $most = [double]($black | Measure-Object -Maximum).Maximum
    if ($r.name -eq "film") {
        $held = @(Get-Events $log "coop_scene_film" | Where-Object { -not $_.data.on -and $_.data.why -eq "scene_ahead" -and $_.data.over }); $held_s = [double]($held | ForEach-Object { [double]$_.data.held_s } | Measure-Object -Maximum).Maximum
        $movie = @($here | Where-Object { $_.data.scene -eq $departure[0] }); $meadows = @(Get-Events $log "coop_map_load_end" | Where-Object { $_.data.level -like "*SpringMeadows*" })
        Say ($held.Count -ge 2) "the movie was skipped while it stood still: $($held.Count) times, after up to $([math]::Round($held_s, 1)) s"
        Say ($movie.Count -eq 3 -and $meadows.Count -ge 3) "the next area came each time: $($meadows.Count) of 3"
        $quit = @(Get-Events $peerLog "along_quit")[0]; $end = if ($quit) { @($done | Where-Object { $_.ts -gt $quit.ts })[0] }
        Say ($end -and $end.ts - $quit.ts -lt 20) "she was gone in the middle of the movie, and yours was over $(if ($end) { [math]::Round($end.ts - $quit.ts, 1) }) s later"
        Say (@(Get-Events $log "game_message_box").Count -ge 1) "a game that is stuck behind an error message stops saying that it is busy"
    } else { Say ($black.Count -ge 2 -and $most -lt 8) "from one cutscene to the next: at most $([math]::Round($most, 1)) s" }
    $holds = @(Get-Events $log "coop_barrier_release" | ForEach-Object { [double]$_.data.waited_s }); $longest = [double]($holds | Measure-Object -Maximum).Maximum
    Say ($longest -lt 31) "the wait after a scene ends by itself: $($holds.Count) time(s), at most $([math]::Round($longest, 1)) s"
    $still = 0; $run = 0; foreach ($e in $look) { if ($e.data.stands_still -and -not $e.data.on) { $run++; if ($run -gt $still) { $still = $run } } else { $run = 0 } }
    Say ($still -lt 32) "the game stood still outside of a cutscene for at most $still s"
    if ($r.name -ne "whole") { Say (@(Get-Events $log "tr_scene_skip").Count -ge $want.Count) "you skipped $(@(Get-Events $log 'tr_scene_skip').Count) times, always together" }
    if ($r.name -eq "lost") {
        $came = @(Get-Events $log "coop_scene_action|coop_scene_catch_up" | Where-Object { $_.data.how -eq "ran" }); Say ($came.Count -ge 1) "the game came after her into the scene that it had missed: $(@($came | ForEach-Object { $_.ev }) -join ' ')"
        $free = @(Get-Events $log "tr_stays_free"); Say ($free.Count -eq 1 -and $free[0].data.stood_still_s -lt 1) "she is in a talk that never comes here, and your game goes on: stood still for $(if ($free) { [math]::Round($free[0].data.stood_still_s, 1) }) of 45 s"
    }
    $waits = @(Get-Events $log "coop_scene_wait" | Where-Object { -not $_.data.on }); $vain = @($waits | Where-Object { $_.data.timeout }); $long = [double]($waits | ForEach-Object { [double]$_.data.waited_s } | Measure-Object -Maximum).Maximum
    Say ($waits.Count -ge 1 -and $vain.Count -eq 0 -and $long -lt 10) "at the first picture your game waited at most $([math]::Round($long, 1)) s, in vain: $($vain.Count)"
    $films = @(Get-Events $log "coop_scene_film" | Where-Object { -not $_.data.on }); $ran = [double]($films | ForEach-Object { [double]$_.data.moved_s } | Measure-Object -Maximum).Maximum
    Say ($films.Count -ge 1 -and $ran -lt 1) "a finished film stands still along with a wait: $($films.Count) time(s), ran on for at most $([math]::Round($ran, 1)) s"
    $lost = @(Get-Events $log "coop_scene_place" | Where-Object { -not $_.data.known }); Say ($lost.Count -eq 0) "the mod knows where each cutscene is, not in: $(@($lost | ForEach-Object { ($_.data.scene -split '\.')[-1] }) -join ', ')"
    Note "where each cutscene comes from: $(@(Get-Events $log 'coop_cinematic_caller' | ForEach-Object { $_.data.action }) -join ' ')"
}
function Test-Body($log) {
    $lost = @(Get-Events $log "tr_lose_body" | Where-Object { $_.data.bodies -gt 0 }); $gone = @(Get-Events $log "tr_body_gone"); $seen = @(Get-Events $log "tr_bodies")
    $let = @(Get-Events $log "own_dropped" | Where-Object { $_.data.why -eq "destroyed by the game" })
    Say ($lost.Count -ge 1 -and $gone.Count -eq 3) "Lune's body was destroyed and thrown away while you watched: $($lost.Count) of 3 times"
    $slow = [double]($lost | ForEach-Object { $t = $_.ts; $d = @($let | Where-Object { $_.ts -ge $t })[0]; if ($d) { $d.ts - $t } else { 99 } } | Measure-Object -Maximum).Maximum
    Say ($lost.Count -ge 1 -and $slow -lt 1) "the mod let go of it at once: after at most $([math]::Round($slow, 2)) s"
    Say ($gone.Count -ge 1 -and -not @($gone | Where-Object { $_.data.called -gt 0 })) "the call that crashed the game was refused"
    Say ($seen.Count -eq 4 -and -not @($seen | Where-Object { $_.data.bodies -gt 0 -and $_.data.hidden -eq $_.data.bodies })) "Lune is never there but invisible: $(@($seen | ForEach-Object { "$($_.data.bodies - $_.data.hidden)/$($_.data.bodies)" }) -join ' ')"
    $here = @(Get-Events $log "coop_scene_here"); Say (@($here | Where-Object { $_.data.scene -like "*LuminizerIntro" }).Count -ge 1) "the cutscene before the crash came: $(@($here | ForEach-Object { ($_.data.scene -split '\.')[-1] }) -join ', ')"
    Note "bodies let go: $(@(Get-Events $log 'own_dropped' | ForEach-Object { $_.data.why }) -join ', '); kept too long elsewhere: $(@(Get-Events $log 'ue_gone_object' | ForEach-Object { $_.data.what }) -join ', ')"
}
$facts = @{}
function Get-Lines($log) {   # lines of each talk: name of the talk's start, number of its last line
    $n = 0
    $out = @(foreach ($e in (Get-Events $log "coop_line")) { if ($e.data.n -le $n) { $n }; $n = [int]$e.data.n })
    @($out + $n | Where-Object { $_ -gt 0 })
}
function Get-Order($log) { @(Get-Events $log "coop_turn_begin" | ForEach-Object { "$($_.turn):$($_.data.actor_kind)" }) -join " " }
function Set-Facts($dir, $log) {   # what "play" gave for the launches after it
    $facts.play = $dir
    $asked = @(Get-Events $log "coop_choice_asked")[-1]   # Maelle's question; the lines after the answer aren't hers to turn in "watch"
    $facts.lines = @(Get-Events $log "coop_line" | Where-Object { $asked -and $_.ts -lt $asked.ts } | ForEach-Object { [int]$_.data.n })[-1]
    $facts.talks = @(Get-Lines $log) -join ","; $facts.order = Get-Order $log
}
# What the game and UE4SS wrote about crashes since then.
function Save-Crashes($since, $to) {
    $own = Join-Path (Split-Path $Saves) "Crashes"
    $new = @(if (Test-Path $own) { Get-ChildItem $own -Directory }) + @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue) | Where-Object { $_ -and $_.LastWriteTime -gt $since }
    foreach ($c in $new) { New-Item -ItemType Directory -Force $to | Out-Null; Copy-Item $c.FullName $to -Recurse -Force }
    if ($new) { Note "crash reports copied: $(@($new).Count)" }
}
function Start-One($r) {
    $t0 = Get-Date
    $dir = Join-Path $batch $r.name
    New-Item -ItemType Directory -Force $dir | Out-Null
    $rec = Join-Path $facts.play "recording.jsonl"; $snap = Join-Path $facts.play "snapshot.sav"
    if ($r.client -and -not ((Test-Path $rec) -and (Test-Path $snap))) { Say $false "skipped: no recording of 'play'"; return }
    Copy-Item $(if ($r.name -eq "body") { $meadow } else { $start }) (Join-Path $Saves "e33coop-test\talkfight.sav") -Force
    $sc = [ordered]@{ name = "talkfight_$($r.name)"; timeout_s = $TimeoutSec; max_turns = 40; close_pause = $true; action_delay_s = 1.5; combo_auto_success = 0
        actions = @($attack, $attack, @{ type = "skill"; skill = "Combo1_Gustave"; combo = @("perfect", "success", "success"); else = $attack }); defense_turns = $defense
        trace = @("OnNextClicked", "OnDialogueInterruptInput", "StartRichDialogueLines", "TryStartTimerToWaitToAutoSkipLines", "ActionStartBattle", "WaitForBattleToFinish", "OnBattleFinished" | ForEach-Object { "${dialogue}:$_" })
        explore = @(if ($r.scenes) { Get-SceneSteps $r } else { Get-Explore $r }); expect = @{ battle_end = "any" } }
    $limit = if ($r.name -eq "whole") { 2400 } elseif ($r.scenes) { 900 } else { $TimeoutSec }
    $sc.timeout_s = $limit
    if ($r.scenes) { $sc.expect = @{} }
    if ($r.watches) { $sc.cards = "mod" }   # nobody closes a card for the watching player but the mod
    if ($r.stays) { $sc.stay_on_victory = $true }
    if ($r.name -eq "duel") { $sc.encounter = "LU_Act1_MaelleTutorialCivilian"; $sc.party = @("Frey") }
    if ($r.client) { $sc.join = $true; $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33join=1", "-e33updates=off") }
    else { $sc.save = "e33coop-test/talkfight"; $sc.wait_players = 1; $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33updates=off") }
    if ($r.name -eq "body") { $sc.launch_args += "-e33owners=Lune:1" }
    $scenario = Join-Path $dir "scenario.json"
    Save-Json $scenario $sc
    if ($r.client) {
        $replay = Join-Path $dir "replay.jsonl"
        [IO.File]::WriteAllLines($replay, [string[]]@([IO.File]::ReadAllLines($rec) | Where-Object { $_.EndsWith("}") -and $_ -notmatch '"type":\s?"(BuildOffer|BuildChunk|EconomyDelta)"' }))
        $peerArgs = @("host", "--port", "7777", "--replay", "`"$replay`"", "--snapshot", "`"$snap`"", "--paced", "1")
    } else {
        $who = [ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true; actions = @(@{ type = "attack"; combo = @("success", "success") }); defense_turns = $defense }
        if ($r.scenes) { $more = Get-SceneStandIn $r; foreach ($k in $more.Keys) { $who[$k] = $more[$k] } } elseif ($r.hers) { $who.steps = @(Get-Steps $(if ($facts.lines) { $facts.lines } else { 10 }) $r.stays) } elseif ($r.name -eq "duel") { $who.steps = $cardSteps } else { $who.talk_along = @{ line_s = 0.3; question_s = 4 } }
        $script = Join-Path $dir "stand-in.json"
        Save-Json $script $who
        $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", "`"$script`"", "--record", "`"$(Join-Path $dir 'recording.jsonl')`"", "--save-out", "`"$(Join-Path $dir 'snapshot.sav')`"")
    }
    $peerLog = Join-Path $dir "stand-in.jsonl"
    $peerArgs += @("--timeout", "$limit", "--log", "`"$peerLog`"")
    $joined = [bool]$r.client
    if ($joined) { $script:peers += Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
    $log = $null
    for ($launch = 1; $launch -le 3; $launch++) {   # build 183: one launch closed itself within seconds, before the mod was loaded
        Start-Sleep 10   # lets Steam notice that the last one is closed
        $t0 = Get-Date
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
        $shot = Get-Date; $crashed = $false
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit + 90) {
            Start-Sleep 1
            if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
            if (-not $joined -and $log -and (Select-String -LiteralPath $log.FullName -Pattern '"ev":"tr_step"' -Quiet)) { $script:peers += Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden; $joined = $true }
            if (((Get-Date) - $shot).TotalSeconds -ge 4) { Save-Picture $dir; $shot = Get-Date }
            if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { $crashed = $true; Start-Sleep 5; break }
        }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if ($log -or $crashed -or (Get-Process $proc -ErrorAction SilentlyContinue)) { break }
        Note "the game closed itself after $([int]((Get-Date) - $t0).TotalSeconds) s, before the mod was loaded (launch $launch)"
        $ue = Join-Path $Win64 "ue4ss\UE4SS.log"
        if (Test-Path $ue) { Copy-Item $ue (Join-Path $dir "UE4SS-launch$launch.log") }
        Start-Sleep 5   # a crash report may still be written
        Save-Crashes $t0 (Join-Path $dir "crash-launch$launch")
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Say $false "the game was still open (crash or stuck), closed it" }
    Stop-All
    Start-Sleep 2
    Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Say $false "the game crashed, crash file copied" }
    if (-not $log) { throw "the mod wrote no log" }
    $log = $log.FullName
    $res = Join-Path $dir "result.json"
    $reason = if (Test-Path $res) { (Get-Content $res -Raw | ConvertFrom-Json).reason } else { "no result" }
    $facts.stuck = $reason -like "talk stuck*"
    Say ($reason -eq "explore done" -or $reason -eq "explore end") "it went through to the end ($reason)"
    if ($r.name -eq "body") { Test-Body $log; return }
    if ($r.scenes) { Test-Scenes $r $log $peerLog; return }
    $talks = @(Get-Lines $log)
    $turns = @(Get-Events $log "coop_turn_begin")
    $ends = @(Get-Events $log "tr_battle_end")
    $order = Get-Order $log
    if ($r.name -ne "duel") { Say ($talks.Count -ge 1) "the talks have lines: $($talks -join ', ')"; Say (-not (Get-Events $log "coop_line_stuck|tr_talk_help")) "no line got stuck" }
    Say ($ends.Count -eq 1 -and $turns.Count -gt 2) "the duel ran to its end: $($turns.Count) turns, result $($ends[0].data.result)"
    if ($r.name -ne "play2") { Say ($ends.Count -eq 1 -and $ends[0].data.result -eq 1) "Gustave won it" }
    $late = @(Get-Events $log "coop_turn_dep_timeout|coop_force_end|coop_barrier_release" | Where-Object { $_.ev -ne "coop_barrier_release" -or $_.data.timeout })
    Say (-not $late) "nobody waited in vain and no fight had to be closed: $(@($late | ForEach-Object { $_.ev }) -join ' ')"
    $cards = @(Get-Events $log "coop_tutorial"); $open = @($cards | Where-Object { $_.data.open }); $shut = @($cards | Where-Object { -not $_.data.open })
    if ($r.name -ne "play2") {
        $slow = [double]($shut | ForEach-Object { $_.data.read_s } | Measure-Object -Maximum).Maximum   # a hand on the keyboard can hide a card that the mod can't close
        Say ($open.Count -gt 0 -and $open.Count -eq $shut.Count -and $slow -lt 10) "tutorial cards opened $($open.Count), closed $($shut.Count), the slowest after $([math]::Round($slow, 1)) s"
    }
    if ($r.name -eq "play") {
        Set-Facts $dir $log
        $q = @(Get-Events $log "coop_question_wait"); Say ($q.Count -ge 1) "your answer waited until she saw the question"
    }
    if ($r.watches) {
        if ($r.name -ne "duel") {
        $steps = @(Get-Events $log "coop_line_next"); $tries = ($steps | ForEach-Object { $_.data.try } | Measure-Object -Maximum).Maximum
        Say ($steps.Count -gt 0 -and $tries -le 12) "your pages turned with hers: $($steps.Count) times, at most $tries tries for one" }
        $closed = @(Get-Events $log "coop_tutorial_watcher"); $most = ($closed | ForEach-Object { $_.data.try } | Measure-Object -Maximum).Maximum
        Say ($closed.Count -gt 0 -and $most -le 8) "the mod closed your cards: $($closed.Count) key presses, at most $most for one, keys $(@($closed | ForEach-Object { $_.data.key } | Select-Object -Unique) -join ' ')"
        Say ($cards.Count -gt 0 -and -not $cards[-1].data.game_paused) "the game ran on after the last card"
    }
    if ($r.name -eq "watch" -and (Test-Path $peerLog)) {
        $hers = @{}; $late = @()
        Get-Events $peerLog "step" | Where-Object { $_.data.do -eq "line" } | ForEach-Object { $hers[$hers.Count + 1] = [double]$_.ts }
        Get-Events $peerLog "talk_seen" | Where-Object { $_.data.what -eq "line" -and $hers.ContainsKey([int]$_.data.n) } | ForEach-Object { $late += [double]$_.ts - $hers[[int]$_.data.n] }
        $most = ($late | Measure-Object -Maximum).Maximum; $half = @($late | Sort-Object)[[int][math]::Floor($late.Count / 2)]
        Say ($late.Count -gt 2 -and $half -lt 1.5) "the same line on both sides: mostly $([math]::Round($half, 1)) s, at most $([math]::Round($most, 1)) s behind her"
    }
    if ($r.stays) {
        $need = @(Get-Events $log "coop_victory_needed"); $shut = @(Get-Events $log "coop_victory_close"); $left = @(Get-Events $log "tr_victory_left")
        Say ($need.Count -eq 1 -and $need[0].data.shown_s -gt 5) "the victory screen stayed until she needed you: $(if ($need) { [math]::Round($need[0].data.shown_s, 1) }) s, for the $(if ($need) { $need[0].data.why })"
        Say ($left.Count -eq 1 -and $left[0].data.ok -and $shut.Count -eq 1) "then it closed by itself: $($shut.Count) time(s) tried"
        $after = @(Get-Events $log "coop_line" | Where-Object { $shut -and $_.ts -gt $shut[0].ts })
        Say ($after.Count -gt 0) "and the talk went on for you: $($after.Count) lines"
    }
    if ($r.client) {
        Say (($talks -join ",") -eq $facts.talks) "the same lines as the leader: $($talks -join ', ') and $($facts.talks)"
        Say ($order -eq $facts.order) "the same turns as the leader"
        $fix = @(Get-Events $log "coop_resync"); Say (-not $fix) "turns the mod had to correct: $($fix.Count)"
    }
    $auto = @(Get-Events $log "tr_talk_state" | Where-Object { $_.data.when -eq "space" })
    if ($auto) { $after = @(Get-Events $log "coop_line" | Where-Object { $_.ts -gt $auto[0].ts -and $_.ts -lt $auto[0].ts + 11 }); Note "auto-play: $($after.Count) lines by themselves in 11 s" }
}
$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-talkfight"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$was = $null
$peers = @()
$back = $false
$savesOk = $false
$good = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    Copy-Item $Saves (Join-Path $safe "saves") -Recurse   # before the game starts
    $was = Get-Files (Join-Path $safe "saves")
    $good = $true
    New-Item -ItemType Directory -Force (Join-Path $Saves "e33coop-test") | Out-Null
    $all = @(
        @{ name = "play"; text = "You have Gustave, she watches" }
        @{ name = "watch"; text = "She has Gustave, you watch (the evening that broke)"; watches = $true; hers = $true }
        @{ name = "victory"; text = "She has Gustave, you stay on the victory screen"; watches = $true; hers = $true; stays = $true }
        @{ name = "join"; text = "You join her game and watch"; watches = $true; client = $true }
        @{ name = "play2"; text = "Maelle's other answer, the fight without the tutorial" }
        @{ name = "chain"; text = "Every cutscene up to the beach, skipped by both, she is in the next one first"; scenes = $true; min = 6 }
        @{ name = "film"; text = "The movie before the beach three times: she pauses it and you both skip it, the last time she is suddenly gone"; scenes = $true; min = 5 }
        @{ name = "body"; text = "You and Lune in Spring Meadows: the game throws her body away, like before the crash"; scenes = $true; min = 3 }
        @{ name = "lost"; text = "She is in a scene that you aren't in"; scenes = $true; min = 5 }
        @{ name = "whole"; text = "Every cutscene up to the beach, watched to the end"; scenes = $true; min = 25 })
    $runs = @($Stages.Split(",") | ForEach-Object { $n = $_; $all | Where-Object { $_.name -eq $n } })   # in the order asked for; "join" compares with "play", so that comes before it
    Write-Host "The game starts $(@($runs).Count) time(s) and plays by itself. Hands off for about $(($runs | ForEach-Object { if ($_.min) { $_.min } else { 5 } } | Measure-Object -Sum).Sum) minutes."
    $last = Get-ChildItem $Work -Directory -Filter "*-talkfight" | Where-Object { $_.FullName -ne $batch } | Sort-Object Name | Select-Object -Last 1
    if ($last) { Save-Crashes $last.CreationTime (Join-Path $batch "earlier-crashes") }   # what the test before this one missed
    $facts.play = Join-Path $batch "play"
    if (@($runs | Where-Object { $_.client }) -and -not @($runs | Where-Object { $_.name -eq "play" })) {   # the newest recording of an earlier test
        $old = Get-ChildItem $Work -Directory -Filter "*-talkfight" | Where-Object { Test-Path (Join-Path $_.FullName "play\recording.jsonl") } | Sort-Object Name | Select-Object -Last 1
        if ($old) { Set-Facts (Join-Path $old.FullName "play") (Get-ChildItem (Join-Path $old.FullName "play") -Filter "e33coop-*.jsonl" | Select-Object -First 1).FullName; Note "with the recording of $($old.Name)" }
    }
    foreach ($r in $runs) {
        Write-Host "$($r.text):"
        try { Start-One $r } catch { Say $false "this launch stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))" }
        Stop-All
        if ($r.name -eq "watch" -and $facts.stuck) {   # the duel is what this is about: seen in any case
            Write-Host "The talk got stuck. Once more, straight into the duel (about 3 minutes):"
            try { Start-One @{ name = "duel"; watches = $true } } catch { Say $false "this launch stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))" }
            Stop-All
        }
    }
} catch {
    $good = $false
    Write-Host "BAD the script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-All
    Start-Sleep 2
    if (Test-Path $keep) {
        Copy-Item $keep $dll -Force
        $back = (Get-FileHash $dll).Hash -eq $before
        if ($back) { Remove-Item $keep }
    } else { $back = (Get-FileHash $dll).Hash -eq $before }
    if ($was) {
        try {
            $now = Get-Files $Saves
            $changed = @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            $extra = @($now.Keys | Where-Object { -not $was.ContainsKey($_) })
            foreach ($f in $changed) { $to = Join-Path $Saves $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe "saves/$f") $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $Saves $f) $to -Force }
            $now = Get-Files $Saves
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out. A copy of all is in $safe"
        } catch { Write-Host "BAD could not check the saves: $($_.Exception.Message). The copy is in $safe" }
    } else { $savesOk = $true }   # nothing was started
}
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host "Everything OK (False here: send the zip all the same): $($back -and $savesOk -and $good)"
Write-Host ($back -and $savesOk -and $good)
