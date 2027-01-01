# Frost and freezing, see docs/DECISIONS.md D55. Four fights in Spring Meadows at level 4 against a Portier, a Lancelier and a Volester.
#   first    by itself, a handful of turns, one launch: only Lune against a Portier, Ice Lance every turn. Does it give frost, and is that to be seen at the health bar?
#   look     by itself, 16 turns at most, one launch: the icons and the frozen bodies. Lune's Ice Lance gives a Portier frost; on her second turn the test freezes it, Gustave and Lune
#            herself. They stand still, and what the game has of ice is shown on them, 4 seconds each with a number on the screen (look_show in the log). Last, the game's own Freeze.
#   ice      by itself, 14 turns at most, one launch: the looks that Dan chose. Only Lune against a Portier, Ice Lance every turn, nothing forced:
#            frost, frozen by the real rules, out of the ice, immune. (The first version froze the Portier and Gustave by force, which looked like a mistake of the game to Dan.)
#   host     by itself, 32 turns at most: the game hosts, fakepeer.exe plays Lune and Sciel and records what the host sends. Two Lanceliers: Lune freezes the first one with Ice Lance,
#            later it is frozen again and Immolation thaws it. The second one is frozen by the test, comes out by itself and is brittle. Maelle's Spark thaws Sciel, Gustave misses a turn.
#   client   by itself: the game joins that recorded fight and plays Lune and Sciel. Both sides must have the same frost at every moment.
#   play     by hand: all four heroes, one player, two pictos each. Ends when the fight is won or lost.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [string]$Stages = "host,client,look,play",
    [int]$Seed = 1234,
    [int]$MaxTurns = 29,
    [int]$SettleSec = 8,
    [int]$PlaySec = 3000,
    [switch]$NoWait,           # don't wait for Enter before the fight by hand (simulate-frost-test.ps1)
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
$keep = "$dll.before-frost-test"
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Build "$pics\up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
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
function Asset($hero, $name) {
    $path = $(if ($hero -eq "Frey") { "Gustave/DA_Skill_Gustave" } else { "$hero/Skills/DA_Skill_$hero" })
    @{ hero = $hero; skill = "/Game/Gameplay/SkillTree/Content/${path}_$name.$(($path -split '/')[-1])_$name" }
}
function Skill($hero, $skill) { @{ hero = $hero; type = "skill"; skill = $skill; combo = @("perfect", "success"); "else" = @{ type = "attack"; combo = @("perfect", "success") } } }

# What the frozen ones wear in "look", one number each (native/ui/frozen_look.cpp, parse): kind | asset | words on the screen | r,g,b | size | speed | feet. "+" adds to the look before.
# skin: in place of the body's surface, surface: a second one over it, own: the body's own in blue. All names come from the game's own files (list-game-files.ps1, 2026-12-31).
# One that a body can't wear is left out while the game runs, its number too.
$looks = @'
skin|FX/FX_Leo/Materials/MI_IceDanseuse|Ice dancer
skin|Characters/Enemies/MonocoMountain/Stalact/MI_IceStalact_Part1_1|Stalact
skin|Characters/Enemies/MonocoMountain/Golem/MI_Ice_Gargant1|Gargant
skin|FX/FX_Leo/Materials/M_IceMonocoEnemies|Mountain enemies
skin|FX/FX_Leo/Materials/M_IceBraseleurIce|Braseleur
skin|FX/FX_Leo/Materials/MI_Ice_Eveque_Alpha|Ice Eveque
skin|Materials/Snow/MI_IceFrozenBlue|Blue ice
surface|FX/FX_Leo/Materials/M_IceBlock_Inst|Ice block over the body
surface|FX/FX_Leo/Materials/M_Ice_FX_Inst1|Ice over the body
surface|FX/FX_Leo/FX/Lune/Frozen_Chain/Materials/M_Ice_Leftover_Inst|Lune's ice over the body
surface|Materials/Snow/MI_SnowStalaTransparent_TwoSided|Clear ice over the body
surface|FX/FX_Leo/Materials/M_MimeFXOverlay|Mime glow in blue|0.16,0.5,1
surface|FX/FX_Leo/Materials/M_FresnelRefraction|Glass over the body|0.16,0.5,1
surface|FX/FX_Leo/Materials/M_OverlayVoid_Inst|Void glow in blue|0.16,0.5,1
own||Own body in blue|0.16,0.5,1
effect|FX/Buff/P_Buff_Freeze|The game's freeze effect
effect|FX/FX_Leo/FX/ElementalFX/ICE/FX_Freeze|Freeze at the feet||||feet
effect|FX/FX_Leo/FX/Enemies/MonocosMountain/FX_MonocosIceSK|Cold mist from the body
effect|FX/FX_Leo/FX/ElementalFX/Ice/FX_PermeateIce|Ice sparks
effect|FX/FX_Leo/FX/Generic/Systems/FX_IceBlockExplosion|Ice block bursting
piece|InfinityBladeEffects/Effects/FX_Meshes/ICE/SM_IceShard_02|Shards
piece|FX/Packs/Luos4elements2/StaticMeshes/SM_4E_IceShards_01;FX/FX_Leo/Materials/M_IceBlock_Inst|Clear shards
piece|Meshes/MonocosMountain/IceConcave/SM_IceConcave_001|Mountain ice
own||Blue body, mist and shards|0.16,0.5,1
+effect|FX/FX_Leo/FX/Enemies/MonocosMountain/FX_MonocosIceSK
+piece|InfinityBladeEffects/Effects/FX_Meshes/ICE/SM_IceShard_02
'@
function Write-Looks($path) {
    $full = { param($m) $p = $m.Value; "/Game/$p.$(($p -split '/')[-1])" }
    $lines = $looks -split "\r?\n" | Where-Object { $_ } | ForEach-Object { $f = $_ -split "\|"; $f[1] = [regex]::Replace($f[1], "[^;]+", $full); $f -join "|" }
    [IO.File]::WriteAllLines($path, [string[]]$lines)   # no BOM
}

$party = @("Frey", "Lune", "Maelle", "Sciel")
$pictos = @{ Frey = @("rewardingmark", "healingparry"); Lune = @("healingmark", "sosshell"); Maelle = @("teamwork", "burningmark"); Sciel = @("cleansingtint", "weakeningmark") }
function New-Scenario($stage) {
    $sc = [ordered]@{
        name = "frost_$stage"; save = "e33coop-test/REPEAT"; add_heroes = @("Maelle", "Sciel"); party = $party; encounter = "SM_Portier*1Lancelier*1Volester*1"; enemy_level = 4
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}
    }
    if ($stage -in "first", "ice") { $sc.party = @("Lune"); $sc.encounter = "SM_Portier*1" }
    foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = $pictos[$h]; picto_level = 1 } }
    if ($stage -eq "play") {
        $sc.manual = $true; $sc.defense = @("manual"); $sc.max_turns = 1000; $sc.timeout_s = $PlaySec - 60
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1")
        return $sc
    }
    $sc.close_pause = $true; $sc.action_delay_s = 1.5; $sc.combo_auto_success = 0; $sc.timeout_s = 1140; $sc.hero_ap = 9
    $sc.immortal_heroes = $true; $sc.hero_hp = 99999; $sc.heal_enemies = $true; $sc.enemy_hp_x = 1; $sc.break_after = 99
    $sc.target_hero = "Frey"; $sc.defense_turns = $defPlan
    if ($stage -eq "first") {
        $sc.target_hero = "Lune"; $sc.action_delay_s = 3; $sc.actions = @(1..4 | ForEach-Object { Skill "Lune" "IceGust" })
        $sc.done = @{ Lune = 4 }; $sc.max_turns = 14; $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3")
        return $sc
    }
    if ($stage -eq "look") {
        $sc.encounter = "SM_Portier*1"; $sc.action_delay_s = 6
        $sc.actions = @((Skill "Lune" "IceGust")) * 6
        $sc.prep = @{ Lune = @(@{}, @{ freeze = @("E0", "H0", "H1", "H2") }, @{}, @{ statuses = @(, @{ unit = "E0"; buff = "Freeze"; stacks = 1; turns = 3 }) }) }
        $sc.done = @{ Lune = 5 }; $sc.max_turns = 16; $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3", "-e33icelooks=$(Join-Path $dir "looks.txt")")
        return $sc
    }
    if ($stage -eq "ice") {
        $sc.target_hero = "Lune"; $sc.action_delay_s = 5; $sc.actions = @(1..5 | ForEach-Object { Skill "Lune" "IceGust" })
        $sc.done = @{ Lune = 5 }; $sc.max_turns = 14; $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3")
        return $sc
    }
    $sc.learn = @((Asset "Frey" "PerfectBreak"), (Asset "Lune" "EarthSpike"), (Asset "Maelle" "FleuretFury")); $sc.actions = $acts
    # H2 Gustave, H3 Sciel. "freeze": the test gives just the frost that freezes them.
    # Two Lanceliers: Lune freezes the first one, the test the second one. So everything fits into 32 turns.
    $sc.encounter = "SM_Lancelier*2"
    $sc.prep = @{ Frey = @(, @{ freeze = @("E1") }); Maelle = @(@{ freeze = @("H3") }, @{ freeze = @("H2") }); Lune = @(@{}, @{}, @{}, @{}, @{ freeze = @("E0") }) }
    $sc.done = @{ Lune = $(if ($stage -eq "host") { 6 } else { 5 }) }
    $sc.max_turns = $MaxTurns + $(if ($stage -eq "host") { 3 } else { 0 })   # the host goes further, so that the recording never ends first
    if ($stage -eq "host") { $sc.wait_players = 1; $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off", "-e33rules=extra=off;normal=100,10,10", "-e33platescard=6") }
    else { $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off", "-e33platescard=6") }
    $sc
}
$defPlan = @(@("fail"), @("parry"), @("fail", "dodge"))
$spark = Skill "Maelle" "Spark"; $spark.target = "enemy:0"
# Lune's always go to the first enemy: fakepeer.exe can't aim at another one.
$second = @("Combo1_Gustave", "Percee") | ForEach-Object { $x = Skill $(if ($_ -eq "Percee") { "Maelle" } else { "Frey" }) $_; $x.target = "enemy:1"; $x }
$acts = @($second[0],
          (Skill "Lune" "IceGust"), (Skill "Lune" "IceGust"), (Skill "Lune" "IceGust"), (Skill "Lune" "RockSlide"), (Skill "Lune" "Immolation"), (Skill "Lune" "IceGust"),
          $spark, $second[1], $second[1], $second[1],
          (Skill "Sciel" "Foretelling2"))

# What the log says about frost.
function Show-Frost($ev, $stage) {
    $auto = $stage -ne "play"
    $rules = @(& $ev '"ev":"balance_rules"'); Say ($rules.Count -and -not $rules[0].data.unreadable) "frost rules: $([regex]::Match("$($rules[0].data.rules)", 'frost o.*?thaw \w+ \w+').Value)"
    foreach ($u in @(& $ev '"ev":"frost_unit"')) { $d = $u.data; Say ($d.base -gt 0 -and $d.level -gt 0 -and $d.step -gt 0) "$($d.who): own speed $([math]::Round($d.base)), now $([math]::Round($d.now)), level $($d.level), $([math]::Round($d.step, 1)) per frost, freezes at $($d.needs)" }
    $gain = @(& $ev '"ev":"frost_gain"')
    Say ($gain.Count -or -not $auto) "ice hits that gave frost: $($gain.Count) ($(@($gain | Select-Object -First 8 | ForEach-Object { "$($_.data.who) +$($_.data.got) for $([math]::Round(100 * $_.data.lost / $_.data.max_hp, 1))% health" }) -join ', '))"
    $seen = @(& $ev '"ev":"frost_ui"'); Say ($seen.Count -or -not $auto) "frost shown at a health bar: $($seen.Count) times ($(@($seen | Select-Object -First 4 | ForEach-Object { $_.data.text }) -join ', '))"
    $slow = @($gain | Where-Object { $_.data.speed -ge $_.data.game })
    Say (-not $slow) "frost that didn't lower the speed: $($slow.Count)"
    $ice = @(& $ev '"ev":"frost_frozen"'); $given = @(& $ev '"ev":"frost_test"')
    Say (($ice.Count -gt $given.Count) -or -not $auto) "frozen: $($ice.Count) times, $($given.Count) of them by the test ($(@($ice | ForEach-Object { "turn $($_.turn) $($_.data.who)" }) -join ', '))"
    $skip = @(& $ev '"ev":"frost_skip"'); $badSkip = @($skip | Where-Object { -not $_.data.ok }); Say (($skip.Count -or -not $auto) -and -not $badSkip) "the game's counter of missed turns: changed $($skip.Count) times, $($badSkip.Count) times not as wanted"
    # A frozen one's turn: nothing may be done in it.
    $missed = @(& $ev '"ev":"frost_turn"' | Where-Object { $_.data.frozen -gt 0 }); $acted = @(& $ev '"ev":"frost_acted"')
    Say (($missed.Count -or -not $auto) -and -not $acted) "turns missed: $($missed.Count), with an action in them all the same: $($acted.Count)"
    $hit = @(& $ev '"ev":"frost_hit"')
    foreach ($k in @(@("physical on a frozen one", 1, 0.25), @("fire that thaws", 2, 1.5), @("physical on a brittle one", 1, 1.25), @("earth on a brittle one", 5, 1.25))) {
        $x = @($hit | Where-Object { $_.data.element -eq $k[1] -and [math]::Abs($_.data.times - $k[2]) -lt 0.001 }); Say ($x.Count -or -not $auto) "$($k[0]), times $($k[2]): $($x.Count) hits"
    }
    $odd = @($hit | Where-Object { $_.data.times -notin 0.25, 1.5, 1.25 }); Say (-not $odd) "hits changed in any other way: $($odd.Count)"
    foreach ($k in @(@("frost_thawed_by_hit", "thawed by a fire skill that hit it"), @("frost_thawed_by_ally", "thawed by an ally's fire skill"), @("frost_out", "came out of the ice by itself"), @("frost_over", "brittle over"), @("frost_immune", "ice hits without frost after a freeze"))) {
        $x = @(& $ev "`"ev`":`"$($k[0])`""); Say ($x.Count -or -not $auto) "$($k[1]): $($x.Count) ($(@($x | Select-Object -First 6 | ForEach-Object { "turn $($_.turn) $($_.data.who)" }) -join ', '))"
    }
}
# The short first fight: each turn in a line, then the two answers.
function Show-First($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_damage|frost_[a-z_]+)"')
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "frost_gain" { "   Ice Lance took $([math]::Round($d.lost)) health, +$($d.got) frost: $($d.frost) of $($d.needs), speed $([math]::Floor($d.speed))" }
            "frost_ui" { "   shown at the health bar: $($d.text)" }
            "frost_frozen" { "   FROZEN" }
            "frost_turn" { if ($d.frozen) { "   misses this turn" } }
            "frost_out" { "   out of the ice, brittle for $($d.after) turns" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $gain = @($all | Where-Object { $_.ev -eq "frost_gain" }); $seen = @($all | Where-Object { $_.ev -eq "frost_ui" })
    Say ($gain.Count) "Ice Lance gives frost: $($gain.Count) times"
    Say ($seen.Count) "frost shown at the health bar: $($seen.Count) times"
}
# The looks that were chosen: wisps while there is frost, ice while frozen, and the own body back afterwards.
function Show-Ice($ev) {
    $look = @(& $ev '"ev":"frozen_look"'); $dress = @(& $ev '"ev":"frozen_dress"')
    $frost = @($look | Where-Object { $_.data.on -and -not $_.data.frozen }); $ice = @($look | Where-Object { $_.data.on -and $_.data.frozen }); $off = @($look | Where-Object { -not $_.data.on })
    Say ($frost.Count) "effect while there is frost: $($frost.Count) ($(@($frost | ForEach-Object { "turn $($_.turn) $($_.data.who)" }) -join '; '))"
    Say ($ice.Count -and -not @($ice | Where-Object { -not $_.data.still }).Count) "in the ice: $($ice.Count) ($(@($ice | ForEach-Object { $_.data.who }) -join '; '))"
    Say ($off.Count) "own body back: $($off.Count)"
    Say ($dress.Count -and -not @($dress | Where-Object { $_.data.bad }).Count) "looks put on: $($dress.Count) $(@($dress | Where-Object { $_.data.bad } | ForEach-Object { $_.data.bad }) -join ' ')"
    Say (-not @(& $ev '"ev":"frost_test"').Count) "nothing was frozen by force"
    foreach ($h in @(& $ev '"ev":"frame_hitch"' | Where-Object { $_.data.steps.frozen_look -gt 15 })) { Write-Host "      stutter of $($h.data.dt_ms) ms, $($h.data.steps.frozen_look) of them by the look" }
}
# The look: icons, portrait, bodies, and which surface was shown when (the pictures are named after the PC's clock).
function Show-Look($ev) {
    $mark = @(& $ev '"ev":"frost_ui"'); Say ($mark.Count -and -not @($mark | Where-Object { -not $_.data.icon }).Count) "icons at the health bar: $($mark.Count) ($(@($mark | Select-Object -First 5 | ForEach-Object { $_.data.text }) -join ', '))"
    $head = @(& $ev '"ev":"frost_portrait"'); Say ($head.Count) "icons at a portrait: $($head.Count) ($(@($head | Select-Object -First 3 | ForEach-Object { $_.data.text }) -join ', '))"
    $on = @(& $ev '"ev":"frozen_look"' | Where-Object { $_.data.on -and $_.data.frozen }); Say ($on.Count -ge 2 -and -not @($on | Where-Object { -not $_.data.still }).Count) "frozen bodies: $($on.Count) ($(@($on | ForEach-Object { "$($_.data.who), $($_.data.meshes) parts" }) -join '; '))"
    $still = @(& $ev '"ev":"frozen_still"'); Say (@($still | Where-Object { $_.data.still }).Count) "stood still: $(@($still | Where-Object { $_.data.still }).Count) times, moved for a hit or a parry: $(@($still | Where-Object { -not $_.data.still }).Count) times"
    $shown = @(& $ev '"ev":"look_show"' | Where-Object { -not $_.data.over }); $seen = @($shown | Where-Object { $_.data.bodies }); Say ($seen.Count) "icy looks shown: $($seen.Count) of $($shown.Count)"
    Say (@(& $ev '"ev":"look_show"' | Where-Object { $_.data.over }).Count) "the whole list was gone through"
    foreach ($x in $shown) { Write-Host "      $($x.data.number) at $([DateTimeOffset]::FromUnixTimeMilliseconds([long](1000 * $x.ts)).LocalDateTime.ToString('HHmmss')) $($x.data.words): $(if ($x.data.bodies) { "on $($x.data.bodies)" } else { 'NOT shown' }) $($x.data.bad)" }
}

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-frost")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$fight = @{}
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        New-Item -ItemType Directory -Force $dir | Out-Null
        $rec = Join-Path $batch "host\recording.jsonl"
        if ($stage -eq "client" -and -not (Test-Path $rec)) { Write-Host "Fight 'client' skipped: no recording from the first one."; continue }
        Stop-Peer
        $scenario = Join-Path $dir "scenario.json"
        if ($stage -eq "look") { Write-Looks (Join-Path $dir "looks.txt") }
        Save-Json $scenario (New-Scenario $stage)
        $limit = $(if ($stage -eq "play") { $PlaySec } else { 1200 })
        $peerArgs = $null
        if ($stage -eq "host") {
            $script = Join-Path $dir "fakeclient.json"
            Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); actions = @($acts | Where-Object { $_.hero -in "Lune", "Sciel" }); defense_turns = $defPlan })
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $rec)
        } elseif ($stage -eq "client") {
            $replay = Join-Path $dir "replay.jsonl"
            [IO.File]::WriteAllLines($replay, [string[]]@(Read-Lines $rec | Where-Object { $_ -notmatch '"type":\s?"(BuildOffer|BuildChunk|EconomyDelta)"' }))
            $peerArgs = @("host", "--port", "7777", "--replay", $replay)
        }
        if ($peerArgs) { $peerArgs += @("--timeout", "$limit", "--log", (Join-Path $dir "fakepeer.jsonl")) }
        if ($stage -eq "client") { Start-Process $fakePeer -ArgumentList $peerArgs -WindowStyle Hidden }
        if ($stage -eq "play") {
            try { [console]::Beep(880, 400); [console]::Beep(1175, 600) } catch { }
            Write-Host ""
            Write-Host "YOUR TURN: the game opens now. You play all four heroes against a Portier, a Lancelier and a Volester. Freeze them with Lune's Ice Lance. Play until you win or lose, the game then closes by itself." -ForegroundColor Green
            if (-not $NoWait) { Read-Host "Press Enter when you are back at the PC" | Out-Null }
        } else { Write-Host "Fight '$stage': by itself, hands off." }
        $size = $(if ($stage -eq "play") { @() } else { @("-windowed", "-ResX=1280", "-ResY=720") })
        & $SteamExe -applaunch 1903340 @size "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
        if ($stage -eq "host") { Start-Process $fakePeer -ArgumentList $peerArgs -WindowStyle Hidden }
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            if (((Get-Date) - $shot).TotalSeconds -ge $(if ($stage -eq "play") { 10 } elseif ($stage -in "first", "look") { 2 } elseif ($stage -eq "ice") { 1 } else { 5 })) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        $res = Join-Path $dir "result.json"
        if (Test-Path $res) { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
        else {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
        }
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if (-not $log) { Write-Host "   BAD no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        if ($stage -eq "first") { Show-First $ev; continue }
        if ($stage -eq "look") { Show-Look $ev; continue }
        if ($stage -eq "ice") { Show-Ice $ev; continue }
        Show-Frost $ev $stage
        if ($stage -eq "play") { continue }
        $fight[$stage] = @{}
        foreach ($t in @(& $ev '"ev":"tr_turn"')) { $fight[$stage][[int]$t.turn] = "$($t.data.actor) " }
        foreach ($e in @(& $ev '"ev":"frost_(gain|frozen|out|over|thawed_by_hit|thawed_by_ally|hit)"')) {
            $x = $e.data; $k = [int]$e.turn
            if ($e.ev -eq "frost_hit") { if ($x.landed) { $fight[$stage][$k] += "[$($x.on) lost $([math]::Round($x.lost)) at $($x.times)] " } }
            else { $fight[$stage][$k] += "[$($e.ev -replace 'frost_') $($x.who) $($x.frost)/$($x.frozen)/$($x.after) speed $([math]::Floor($x.speed))] " }
        }
        if ($stage -eq "client") {
            $fix = @(& $ev '"ev":"coop_resync"')
            Say (-not $fix) "turns the mod had to correct: $($fix.Count)"
            foreach ($f in $fix) { Write-Host "      turn $($f.turn): $($f.data.diff | ConvertTo-Json -Compress -Depth 6)" }
            $x = $fight.host; $y = $fight.client
            $last = [math]::Min(($x.Keys | Measure-Object -Maximum).Maximum, ($y.Keys | Measure-Object -Maximum).Maximum)   # may be cut off halfway
            $both = @($x.Keys | Where-Object { $y.ContainsKey($_) -and $_ -lt $last } | Sort-Object)
            $diff = @($both | Where-Object { $x[$_] -ne $y[$_] })
            Say ($both.Count -ge 5 -and -not $diff) "both sides compared: $($both.Count) turns, $($diff.Count) different"
            foreach ($t in $diff) { Write-Host "      turn ${t}, host:   $($x[$t])"; Write-Host "      turn ${t}, client: $($y[$t])" }
        }
    }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-Peer
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    if (-not $hadPics -and (Test-Path $gamePics)) { Remove-Item $gamePics -Recurse }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
    # Here, so that a run stopped with Ctrl+C leaves its zip as well.
    try { Stop-Transcript | Out-Null } catch { }
    $zip = "$batch.zip"
    for ($i = 1; $i -le 10; $i++) {
        try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
        catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
    }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
