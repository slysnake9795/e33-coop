# Wards, see docs/DECISIONS.md D69. One fight by itself, one launch: Gustave and Lune against the Eveque of the story (one Ward, three plates), until Lune has had 7 turns, 34 turns at most.
# The heroes take every hit and can't die, the Eveque can't either. Gustave only does the physical combo, which must not touch the Ward. Lune:
#   turn 1, 2   Electrify, its hits critical for sure: no Shock while the Ward is up, then it breaks, and the hits after that give Shock
#   turn 3      Ice Lance: frost, now that the Ward is gone
#   turn 4      the Eveque is one stack short: Overloaded. When that is over, the Ward comes back
#   turn 5, 6   Electrify on the new Ward
#   turn 7      the test freezes the Eveque: when it comes out of the ice, the Ward comes back again
# -Stage act1: three short fights by themselves, plates and Wards of Act 1's other enemies. What each enemy must start with stands in $expect.
#   lusters     Cruler, two Lusters, Bruler, level 8: two Lusters with a Ward and no plates, four small health bars close together
#   cultists    two swords and greatsword, level 19: plates and a Ward at the same small bar
#   lampmaster  four plates and three Wards, the most there is
#   Gustave's combo on the first enemy (not its Ward). Lune breaks a Ward with Electrify and hits the same enemy with Ice Lance; on normal enemies the Ward must not come back.
# -Stage burn: one fight against the same Eveque, until Lune has had 2 turns, about 10 turns in all. Lune only casts Immolation (Fire and 3 Burn), its hits critical for sure.
#   turn 1      the hit breaks the Ward: no Burn from it
#   turn 2      before it the test gives the Eveque 4 Burn, 5 turns long, and freezes it. Immolation thaws it, the Ward comes back: no new Burn, but the old one goes on
#   then        the thawed Eveque moves and attacks as always (build 268: it stayed in one pose and the fight stopped), and the test ends when Lune's turn comes
# Three beeps at the end, whatever happens. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [ValidateSet("eveque", "act1", "burn")][string]$Stage = "eveque",
    [int]$SettleSec = 8,
    [string]$Win64 = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Binaries\Win64",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
. (Join-Path $PSScriptRoot "start-game.ps1")
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-ward-test"
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Build "$pics\ward_up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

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

function New-Scenario {
    $elec = Skill "Lune" "Electrify"; $ice = Skill "Lune" "IceGust"
    $sc = [ordered]@{
        name = "ward"; save = "e33coop-test/REPEAT"; party = @("Frey", "Lune"); encounter = "SM_Eveque_ShieldTutorial*1"; enemy_level = 3
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}; learn = @(, (Asset "Lune" "Electrify"))
        close_pause = $true; action_delay_s = 1.5; combo_auto_success = 0; timeout_s = 560; hero_ap = 9
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 1; break_after = 99
        defense_turns = @(, @("fail")); sure_crits = @(, "Electrify")
        prep = @{ Lune = @(@{}, @{}, @{}, @{ shock = @(, "E0") }, @{}, @{}, @{ freeze = @(, "E0") }) }
        actions = @((Skill "Frey" "Combo1_Gustave"), $elec, $elec, $ice, $elec, $elec, $elec, $elec)
        done = @{ Lune = 7 }; max_turns = 34; launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platesui=1", "-e33platescard=3")
    }
    foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
    $sc
}
$fights = $(if ($Stage -eq "act1") { @("lusters", "cultists", "lampmaster") } else { @("fight") })
$expect = @{   # plates, Wards
    lusters = @{ GO_Cruler = @(2, 0); GO_Luster = @(0, 1); GO_Bruler = @(1, 0) }; cultists = @{ SC_CultistDualSword = @(1, 1); SC_CultistHeavy = @(3, 1) }; lampmaster = @{ SC_LampMaster = @(4, 3) }
}
function New-Act1Scenario($fight) {
    $where = @{ lusters = @("GO_Cruler*1Luster*2Bruler*1", 8, 8, 5, 1); cultists = @("SC_CultistDualSword*1HeavyCultist*1", 19, 20, 10, 1); lampmaster = @("SC_LampMaster", 19, 20, 10, 0) }[$fight]   # encounter, its level, the heroes', their weapons', Lune's target
    $sc = New-Scenario
    $sc.name = "ward_$fight"; $sc.encounter = $where[0]; $sc.enemy_level = $where[1]; $sc.Remove("prep"); $sc.max_turns = 30; $sc.enemy_hp_x = 3   # nobody dies to one hit
    foreach ($h in $sc.party) { $sc.builds[$h].level = $where[2]; $sc.builds[$h].weapon = $where[3] }
    $combo = Skill "Frey" "Combo1_Gustave"; $combo.target = "enemy:0"
    $elec = Skill "Lune" "Electrify"; $elec.target = "enemy:$($where[4])"; $ice = Skill "Lune" "IceGust"; $ice.target = $elec.target
    $sc.actions = @($combo, $elec, $elec, $ice, $ice); $sc.done = @{ Lune = $(if ($fight -eq "lampmaster") { 2 } else { 4 }) }
    $sc
}
function New-BurnScenario {
    $sc = New-Scenario
    $sc.name = "ward_burn"; $sc.max_turns = 14; $sc.done = @{ Lune = 2 }; $sc.sure_crits = @(, "Immolation"); $sc.builds.Lune.weapon = 5   # one hit is to break the Ward
    $sc.prep = @{ Lune = @(@{}, @{ statuses = @(, @{ unit = "E0"; buff = "Burn"; stacks = 4; turns = 5 }); freeze = @(, "E0") }) }   # 4 stacks: not from a skill
    $fire = Skill "Lune" "Immolation"; $sc.actions = @((Skill "Frey" "Combo1_Gustave"), $fire, $fire, $fire)
    $sc
}
# In the order of the log: the Ward as it was before a hit decides about the Burn that follows it.
function Show-Burn($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_action_fallback|ward_unit|ward_hit|ward_back|ward_burn_gain|burn_warded|frost_frozen|frozen_still|coop_enemy_hit|tr_buffs)"')
    $up = $null; $speed = $null; $struck = $false; $after = 0; $kept = 0; $broke = 0; $stuck = 0; $wrong = 0; $late = 0; $off = 0; $had = 0; $ran = 0; $backs = 0; $burn = 0
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { if ($up -eq "breaking") { $up = "no" }; if ($struck) { $after++; $struck = $false }; "turn $($e.turn): $($d.actor)" }
            "tr_action_fallback" { "   COULD NOT do $($d.secondary): $($d.why)" }
            "ward_unit" { $up = "up"; "   $($d.enemy): $($d.wards) Ward(s) of $($d.strong)" }
            "ward_hit" { if (-not $d.left) { $up = "breaking" }; "   hit of element $($d.element) took $([math]::Round($d.lost)): Wards $($d.left_before) -> $($d.left), worn $($d.worn_before) -> $($d.worn) of $($d.strong)" }
            "ward_back" { $up = "up"; $backs++; $had = $burn; "   A WARD IS BACK after $($d.why), Burn on it: $burn" }
            "frost_frozen" { "   FROZEN" }
            "burn_warded" { if ($up -eq "no") { $late++ } elseif ($up -eq "breaking") { $broke++ } else { $kept++ }; if ($d.taken_off) { $off++ }; "   no Burn ($($d.stacks) stacks), $(if ($up -eq "breaking") { 'this hit broke the Ward' } else { 'the Ward is up' }). Burn on it: $($d.has)" }
            "ward_burn_gain" { if ($up -ne "no") { $wrong++ } elseif ($d.stacks -ne 4) { $stuck++ }; $burn += [int]$d.stacks; "   +$($d.stacks) Burn" }
            "frozen_still" { if ($null -ne $d.speed) { $speed = $d.speed; "   out of the ice, speed of its animations: $speed" } }
            "coop_enemy_hit" { if ($null -ne $speed) { $struck = $true }; "   the Eveque's attack lands" }
            "tr_buffs" { $n = 0; foreach ($b in ([string]$d.buffs -split " ")) { if ($b -match "^BP_BattleBuff_Burn_C:(\d+):") { $n += [int]$Matches[1] } }; if ($backs -and $up -eq "up" -and $n) { $ran++ }; if ($n -ne $burn) { "   Burn on it now: $n" }; $burn = $n }
        }
        if ($line) { Write-Host "      $line" }
    }
    Say ($kept) "Burn kept off by a Ward: $kept times"
    Say ($broke) "Burn kept off after the hit that broke it: $broke times"
    if ($stuck) { Say $true "Burn once the Ward was gone: $stuck times" }
    Say (-not $wrong) "Burn in spite of a Ward: $wrong"
    Say (-not $late) "Burn kept off without a Ward: $late"
    Say ($backs) "a Ward came back: $backs times, with $had Burn there"
    Say ($ran) "the old Burn went on under the new Ward: $ran turns"
    Say ($speed -eq 1) "speed of the animations after the thaw: $speed (wanted 1)"
    Say ($after) "attacks of the thawed Eveque that ended, so that the next turn came: $after"
    Say (-not $off) "Burn that stuck first and was taken off again: $off"
}
function Show-Act1($ev, $fight) {
    $want = $expect[$fight]
    $all = @(& $ev '"ev":"(tr_action_fallback|armor_plates|ward_[a-z_]+|plates_ui|plates_place|plates_picture_error|frost_(warded|gain)|shock_(warded|gain))"')
    foreach ($f in @($all | Where-Object { $_.ev -eq "tr_action_fallback" })) { Write-Host "      COULD NOT do $($f.data.secondary): $($f.data.why)" }
    $first = @(& $ev '"ev":"tr_turn"')[0]; Say (@($first.data.state.enemies).Count -ge $want.Count) "enemies in the fight: $(@($first.data.state.enemies).Count)"
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    $plates = @(& $of "armor_plates"); $unit = @(& $of "ward_unit")
    foreach ($who in ($want.Keys | Sort-Object)) {
        $p = @($plates | Where-Object { $_.data.enemy -eq $who }); $w = @($unit | Where-Object { $_.data.enemy -eq $who })
        $np = $(if ($p) { $p[0].data.plates } else { 0 }); $nw = $(if ($w) { $w[0].data.wards } else { 0 })
        Say ($np -eq $want[$who][0] -and $nw -eq $want[$who][1]) "$($who): $np plates, $nw Wards$(if ($w) { " of $($w[0].data.strong)" }) (wanted $($want[$who][0]) and $($want[$who][1]))"
    }
    $other = @(@($plates + $unit) | Where-Object { -not $want.ContainsKey([string]$_.data.enemy) }); Say (-not $other.Count) "others with plates or Wards: $($other.Count)"
    $hit = @(& $of "ward_hit"); foreach ($h in $hit) { Write-Host "      turn $($h.turn): hit of element $($h.data.element) on $($h.data.who) $($h.data.spot) took $([math]::Round($h.data.lost)): Wards $($h.data.left_before) -> $($h.data.left), worn $($h.data.worn) of $($h.data.strong)" }
    Say (-not @($hit | Where-Object { $_.data.element -le 1 -and ($_.data.left -ne $_.data.left_before -or $_.data.worn -ne $_.data.worn_before) }).Count) "physical hits left the Wards alone"
    $broke = @($hit | Where-Object { $_.data.broke }); Say ($broke.Count) "Wards broken: $(($broke | ForEach-Object { $_.data.broke } | Measure-Object -Sum).Sum)"
    $held = @(& $of "shock_warded").Count + @(& $of "frost_warded").Count; Say ($held) "hits whose frost or Shock a Ward kept off: $held"
    if ($fight -ne "lampmaster") {
        $gain = @(@(& $of "frost_gain") + @(& $of "shock_gain") | Where-Object { $_.data.enemy }); Say ($gain.Count) "frost or Shock once a Ward was gone: $($gain.Count) times"
        Say (-not @(& $of "ward_back").Count) "Wards that came back on a normal enemy: $(@(& $of "ward_back").Count)"
    }
    $pui = @(& $of "plates_ui"); $wui = @(& $of "ward_ui"); $bad = @($pui | Where-Object { $_.data.pictures -ne $_.data.wanted }) + @($wui | Where-Object { $_.data.drawn -ne $_.data.wanted })
    foreach ($n in @($want.Values | ForEach-Object { $_[0] } | Where-Object { $_ } | Sort-Object -Unique)) { Say (@($pui | Where-Object { $_.data.start -eq $n }).Count) "drawn: $n plate(s)" }
    foreach ($n in @($want.Values | ForEach-Object { $_[1] } | Where-Object { $_ } | Sort-Object -Unique)) { Say (@($wui | Where-Object { $_.data.start -eq $n }).Count) "drawn: $n Ward(s)" }
    Say (-not $bad.Count) "drawn with a picture missing: $($bad.Count)"
}
# Each turn in a line, then the answers.
function Show-Ward($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_action_fallback|balance_rules|armor_plates|ward_[a-z_]+|plates_picture_error|frost_(warded|gain|frozen|out)|shock_(warded|gain|overload|overload_gone))"')
    $up = $null; $early = 0; $late = 0
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "tr_action_fallback" { "   COULD NOT do $($d.secondary): $($d.why)" }
            "ward_unit" { $up = $d.wards -gt 0; "   $($d.enemy): $($d.wards) Ward(s) of $($d.strong)" }
            "ward_hit" { $up = $d.left -gt 0; "   hit of element $($d.element) took $([math]::Round($d.lost)): Wards $($d.left_before) -> $($d.left), worn $($d.worn_before) -> $($d.worn) of $($d.strong)" }
            "ward_back" { $up = $true; "   A WARD IS BACK after $($d.why): $($d.left) of $($d.start)" }
            "ward_from_host" { "   Wards CORRECTED by the host" }
            "shock_warded" { if (-not $up) { $late++ }; "   no Shock, the Ward is up" }
            "frost_warded" { if (-not $up) { $late++ }; "   no frost, the Ward is up" }
            "shock_gain" { if ($up) { $early++ }; "   +$($d.got) Shock: $($d.stacks) of $($d.needs)" }
            "frost_gain" { if ($up) { $early++ }; "   +$($d.got) frost: $($d.frost) of $($d.needs)" }
            "shock_overload" { "   OVERLOADED" }
            "shock_overload_gone" { "   Overloaded is over" }
            "frost_frozen" { "   FROZEN" }
            "frost_out" { "   out of the ice" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    $unit = @(& $of "ward_unit"); Say ($unit.Count -eq 1 -and $unit[0].data.enemy -eq "SM_Boss_Eveque_ShieldTutorial" -and $unit[0].data.wards -eq 1 -and $unit[0].data.strong -eq 81) "Wards at the start: $(@($unit | ForEach-Object { "$($_.data.enemy) $($_.data.wards) of $($_.data.strong)" }) -join ', ')"
    $plates = @(& $of "armor_plates"); Say ($plates.Count -eq 1 -and $plates[0].data.plates -eq 3) "plates beside it: $(@($plates | ForEach-Object { $_.data.plates }) -join ', ')"
    $hit = @(& $of "ward_hit"); $phys = @($hit | Where-Object { $_.data.element -le 1 }); $elem = @($hit | Where-Object { $_.data.element -gt 1 })
    Say ($phys.Count -and -not @($phys | Where-Object { $_.data.left -ne $_.data.left_before -or $_.data.worn -ne $_.data.worn_before }).Count) "physical hits that left the Ward alone: $($phys.Count)"
    Say ($elem.Count) "elemental hits on a Ward: $($elem.Count)"
    Say (@($elem | Where-Object { $_.data.broke }).Count) "Wards broken: $(@($elem | Where-Object { $_.data.broke }).Count)"
    $held = @(& $of "shock_warded").Count + @(& $of "frost_warded").Count; Say ($held) "hits whose frost or Shock the Ward kept off: $held"
    Say (-not $early) "frost or Shock in spite of a Ward: $early"
    Say (-not $late) "frost or Shock kept off without a Ward: $late"
    $frost = @(& $of "frost_gain"); $shock = @(& $of "shock_gain"); Say ($frost.Count -and $shock.Count) "once it was gone: frost $($frost.Count) times, Shock $($shock.Count) times"
    $back = @(& $of "ward_back"); foreach ($w in "overload", "freeze") { Say (@($back | Where-Object { $_.data.why -eq $w }).Count) "a Ward came back after $($w): $(@($back | Where-Object { $_.data.why -eq $w }).Count)" }
    $ui = @(& $of "ward_ui"); $wrong = @($ui | Where-Object { $_.data.drawn -ne $_.data.wanted })
    Say ($ui.Count -and -not $wrong.Count) "drawn at the health bar: $($ui.Count) times, $($wrong.Count) times with a picture missing"
    Say (@($ui | Where-Object { $_.data.look -gt 0 }).Count -and @($ui | Where-Object { $_.data.bursting }).Count) "seen worn $(@($ui | Where-Object { $_.data.look -gt 0 }).Count) times, shattering $(@($ui | Where-Object { $_.data.bursting }).Count) times"
    Say (-not @(& $of "ward_from_host").Count) "Wards the host had to correct: $(@(& $of "ward_from_host").Count)"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-ward")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($fight in $fights) {
        $dir = Join-Path $batch $fight
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario $(if ($Stage -eq "act1") { New-Act1Scenario $fight } elseif ($Stage -eq "burn") { New-BurnScenario } else { New-Scenario })
        $limit = 600
        if ($Stage -eq "act1") { Write-Host "Fight '$fight', $([array]::IndexOf($fights, $fight) + 1) of $($fights.Count): by itself, hands off." } else { Write-Host "One fight by itself, hands off. About $(if ($Stage -eq "burn") { 2 } else { 4 }) minutes, three beeps when it is over." }
        $t0 = Start-Game $SteamExe $scenario $dir $Win64 $Saves
        if (-not $t0) { Write-Host "   BAD the game never came up in this fight"; continue }
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            if (((Get-Date) - $shot).TotalSeconds -ge 2) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        $res = Join-Path $dir "result.json"
        if (Test-Path $res) { $r = Get-Content $res -Raw | ConvertFrom-Json; Say ($r.status -ne "fail" -or $r.reason -eq "everything planned was played") "ended: $($r.reason)" }
        else {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
        }
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if (-not $log) { Write-Host "   BAD the game left no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        if ($Stage -eq "act1") { Show-Act1 $ev $fight } elseif ($Stage -eq "burn") { Show-Burn $ev } else { Show-Ward $ev }
    }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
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
    1..3 | ForEach-Object { try { [console]::Beep(1000, 500) } catch { }; Start-Sleep -Milliseconds 200 }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
