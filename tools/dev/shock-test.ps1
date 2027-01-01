# Shock, Conductive Shock and Overloaded, and the picto Critical Burn, see docs/DECISIONS.md D62. One fight by itself, one launch, four turns of Lune's, 26 turns at most.
# Lune takes every hit: a parry would bring a counterattack, which can jump too. Only Lune, against a Portier, a Lancelier and a Volester, at level 6 so that Electrify doesn't kill them. Electrify every time, its first three hits are critical for sure. Lune wears Critical Burn.
#   turn 1   the first enemy, one Fire Stain: shock, and it jumps to the ones beside it
#   turn 2   the second one, a Lightning Stain too: Conductive Shock, that Stain is spent
#   turn 3   the third one burns and is one stack short: Overloaded, with Rush
#   turn 4   Immolation on the third one: fire hurts it 25 percent more
#   -Stage long: Conductive Shock on the Portier on turn 1 (a Volester in the air dodges skills, so it stayed unseen in the first run), two Immolations whose damage jumps, then Thunderfall.
#   -Stage gustave: only Gustave. The test shocks the Portier, one stack short. Overcharge with full Charges makes it conductive, its sure critical hit adds no stack (or the Portier would be
#            Overloaded). Then two Lumiere Assaults whose damage jumps, and another full Overcharge.
#   -Stage look: to watch. Lune and Gustave against the same three enemies. On Lune's first turn the test shocks the Portier and both heroes, then the looks of the list below ($looks), from -First on,
#            come one after the other, 4 seconds each, with a number on the screen (ui/frozen_look.cpp). The heroes wait meanwhile. Before and after it: the looks that were chosen.
#            Then Electrify makes the Lancelier conductive (turn 1) and overloads the Portier (turn 2).
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [ValidateSet("first", "long", "gustave", "look")][string]$Stage = "first",
    [int]$First = 1,     # look: begin with that number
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
$keep = "$dll.before-shock-test"
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Build "$pics\up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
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

# The looks, one per line (+: belongs to the one before it): kind|file|words|color|size|speed|where, see frozen_look.cpp. All names come from the game's own files (list-game-files.ps1).
# A surface that a body can't wear is left out while the game runs, its number too.
$looks = @'
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|Lightning sparks
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_LightningOnceSmall|Small arcs all over||||spread
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_Lightning|Lightning
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_LightningRework|Lightning, newer
effect|Characters/Enemies/YellowForest/Boss_Scavenger/PlaceHolder_FX/FX_ElectricCharge|Electric charge
effect|FX/FX_Leo/FX/Lune/Orbs/Systems/FX_Orb_Electric|Electric orb
effect|FX/FX_Leo/FX/Lune/Thunder_Fall/Systems/FX_Thunder_Fall_Charge|Thunderfall charge
effect|FX/FX_Leo/FX/Lune/Thunder_Fall/Systems/NS_Impact_Electric1|Thunderfall impacts all over||||spread
effect|FX/Packs/Realistic_Starter_VFX_Pack_Niagara/Niagara/Destruction/NS_Destruction_Electric|Short circuit
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_BallLightning|Ball lightning
effect|FX/FX_Leo/FX/Weapons/Systems/FX_ShardsLightning|Lightning shards
effect|FX/FX_Leo/FX/Generic/Systems/FX_MecanicalSparks|Sparks all over||||spread
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_ExplosionLightning|Lightning bursts
surface|FX/FX_Leo/Materials/M_MimeFXOverlay|Electric glow|1,0.8,0.15
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Metal_Lightning_Alpha|Thunder Eveque, metal
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Wood_Lightning_Alpha|Thunder Eveque, wood
surface|FX/FX_Leo/Materials/M_MimeFXOverlay|Glow and lightning sparks|1,0.8,0.15
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||more
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_BallLightning|Small ball lightning and sparks||0.45
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||more
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Metal_Lightning_Alpha|Thunder Eveque and lightning sparks
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||more
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|Lightning sparks in blue|0.1,0.35,1|||more
effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_BallLightning|Ball lightning in blue|0.1,0.35,1|0.45
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Metal_Lightning_Alpha|Overloaded, dark
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||4
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Wood_Lightning_Alpha|Overloaded, brighter
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||4
skin|Characters/Enemies/SpringMeadows/Eveque_Boss/Alpha_Mat/MI_Eveque_Wood_Lightning_Alpha|Overloaded, brighter with ball lightning
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_PermeateLightning|||||4
+effect|FX/FX_Leo/FX/ElementalFX/Lightning/FX_BallLightning|||0.45||2
'@
function Write-Looks($path) {
    $lines = $looks -split "\r?\n" | Where-Object { $_ } | ForEach-Object { $f = $_ -split "\|"; $f[1] = "/Game/$($f[1]).$(($f[1] -split '/')[-1])"; $f -join "|" }
    [IO.File]::WriteAllLines($path, [string[]]$lines)   # no BOM
}
function New-Scenario {
    $elec = { param($n) $x = Skill "Lune" "Electrify"; $x.target = "enemy:$n"; $x }
    $fire = Skill "Lune" "Immolation"; $fire.target = "enemy:2"
    $sc = [ordered]@{
        name = "shock_$Stage"; save = "e33coop-test/REPEAT"; add_heroes = @("Maelle", "Sciel"); party = @("Lune"); encounter = "SM_Portier*1Lancelier*1Volester*1"; enemy_level = 6
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{ Lune = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
        pictos = @{ Lune = @("CritChanceOnBurn") }; learn = @(, (Asset "Lune" "Electrify"))
        close_pause = $true; action_delay_s = 3; combo_auto_success = 0; timeout_s = 560; hero_ap = 9
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 1; break_after = 99
        target_hero = "Lune"; defense_turns = @(, @("fail")); sure_crits = @(, "Electrify")
        lune_stains = @(@(, 2), @(2, 4), @(, 2), @(, 3))
        prep = @{ Lune = @(@{}, @{}, @{ shock = @(, "E2"); statuses = @(, @{ unit = "E2"; buff = "Burn"; stacks = 3; turns = 3 }) }, @{}) }
        actions = @((& $elec 0), (& $elec 1), (& $elec 2), $fire)
        done = @{ Lune = 4 }; max_turns = 26; launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3")
    }
    if ($Stage -eq "long") {
        $fire.target = "enemy:0"; $sc.learn = @((Asset "Lune" "Electrify"), (Asset "Lune" "Thunderfall")); $sc.sure_crits = @("Electrify", "ThunderFall"); $sc.prep = @{}
        $sc.lune_stains = @(@(2, 4), @(, 3), @(, 3), @(2, 4)); $sc.actions = @((& $elec 0), $fire, $fire, (Skill "Lune" "ThunderFall"))
    }
    if ($Stage -eq "gustave") {
        $over = Skill "Frey" "UnleashCharge"; $over.target = "enemy:0"; $plain = Skill "Frey" "Combo1_Gustave"; $plain.target = "enemy:0"
        $sc.party = @(, "Frey"); $sc.target_hero = "Frey"; $sc.Remove("pictos"); $sc.Remove("learn"); $sc.Remove("lune_stains")
        $sc.builds = @{ Frey = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
        $sc.sure_crits = @(, "UnleashCharge"); $sc.full_charge = @(1, 4); $sc.prep = @{ Frey = @(, @{ shock = @(, "E0") }) }
        $sc.actions = @($over, $plain, $plain, $over); $sc.done = @{ Frey = 4 }
    }
    if ($Stage -eq "look") {
        $sc.party = @("Frey", "Lune"); $sc.Remove("pictos"); $sc.action_delay_s = 6
        foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
        $sc.prep = @{ Lune = @(@{ shock = @("E0", "H0", "H2") }, @{ shock = @(, "E0") }) }; $sc.lune_stains = @(@(2, 4), @(, 2), @(, 2))
        $sc.actions = @((& $elec 2), (& $elec 0), (& $elec 0)); $sc.done = @{ Lune = 3 }; $sc.max_turns = 24
        $sc.launch_args += "-e33shocklooks=$(Join-Path $dir "looks.txt")", "-e33lookfirst=$First"
    }
    $sc
}
# Which look was shown when (the pictures are named after the PC's clock).
function Show-Look($ev) {
    $shown = @(& $ev '"ev":"look_show"' | Where-Object { -not $_.data.over }); $seen = @($shown | Where-Object { $_.data.bodies })
    Say ($seen.Count) "lightning looks shown: $($seen.Count) of $($shown.Count)"
    Say (@(& $ev '"ev":"look_show"' | Where-Object { $_.data.over }).Count) "the whole list was gone through"
    $own = @(& $ev '"ev":"shock_look"' | Where-Object { $_.data.on -and $_.data.dressed })
    Say (@($own | Where-Object { -not $_.data.overloaded -and -not $_.data.conductive }).Count) "the look of shock: on $(@($own | Where-Object { -not $_.data.overloaded -and -not $_.data.conductive }).Count)"
    Say (@($own | Where-Object { $_.data.overloaded }).Count) "the look of Overloaded: on $(@($own | Where-Object { $_.data.overloaded }).Count)"
    Say (@($own | Where-Object { $_.data.conductive }).Count) "the look of Conductive Shock: on $(@($own | Where-Object { $_.data.conductive }).Count)"
    $blue = @($shown | Where-Object { $_.data.words -match 'in blue' }); $colors = @(& $ev '"ev":"frozen_dress"' | Where-Object { $_.data.colors -and $_.data.made })
    Say (-not $blue -or $colors.Count) "effects recolored: $($colors.Count)"
    foreach ($x in $shown) { Write-Host "      $($x.data.number) at $([DateTimeOffset]::FromUnixTimeMilliseconds([long](1000 * $x.ts)).LocalDateTime.ToString('HHmmss')) $($x.data.words): $(if ($x.data.bodies) { "on $($x.data.bodies)" } else { 'NOT shown' }) $($x.data.bad)" }
    foreach ($x in @(& $ev '"ev":"look_larger"')) { Write-Host "      larger on $($x.data.who): $($x.data.tall) times, $($x.data.set)" }
    foreach ($x in @(& $ev '"ev":"look_effect"')) { Write-Host "      can be changed in $("$($x.data.name)" -replace '.*\.'): $($x.data.knobs)$($x.data.bad)" }
    foreach ($h in @(& $ev '"ev":"frame_hitch"' | Where-Object { $_.data.steps.frozen_look -gt 15 })) { Write-Host "      stutter of $($h.data.dt_ms) ms, $($h.data.steps.frozen_look) of them by the looks" }
}
# Each turn in a line, then the answers.
function Show-Shock($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_action_fallback|balance_rules|shock_[a-z_]+|hs_second_stain|hs_stain_kept|hs_take_params|pi_burn_[a-z]+|fixed_hit_[a-z]+)"')
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "tr_action_fallback" { "   COULD NOT do $($d.secondary): $($d.why)" }
            "shock_gain" { "   critical lightning hit on $($d.spot) took $([math]::Round($d.lost)), +$($d.got) shock: $($d.stacks) of $($d.needs)$(if ($d.conductive) { ', conductive' })" }
            "shock_jump" { "   $([math]::Round(100 * $d.share)) percent of $([math]::Round($d.lost)) jumps from $($d.from) to $($d.to): took $([math]::Round($d.took)), plates and limit leave $([math]::Round($d.wanted))" }
            "shock_ui" { "   shown at the health bar: $($d.text)" }
            "shock_conductive" { "   CONDUCTIVE on $($d.spot), $($d.turns) turns" }
            "hs_stain_kept" { "   second Stain kept: no shock to extend" }
            "hs_second_stain" { "   second Stain spent: $($d.before) -> $($d.after)" }
            "shock_test" { "   the test gives $($d.spot) $($d.stacks) of $($d.needs) shock" }
            "shock_overcharge" { "   OVERCHARGE makes it conductive: $($d.stacks) of $($d.needs), $($d.turns) turns" }
            "shock_overload" { "   OVERLOADED: $($d.spot)" }
            "shock_gone" { "   shock over on $($d.spot)" }
            "shock_over_hit" { "   hit on the overloaded one, element $($d.final_element), times $($d.times)" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    $first = @(& $ev '"ev":"tr_turn"')[0]; $foes = @($first.data.state.enemies).Count; Say ($foes -eq 3) "enemies in the fight: $foes"
    $rules = @(& $of "balance_rules"); Say ($rules.Count -and "$($rules[0].data.rules)" -match 'shock on;shock 1 ') "shock is on: $([regex]::Match("$($rules[0].data.rules)", 'shock on.*?overload [\d. ]+').Value)"
    $gain = @(& $of "shock_gain"); Say ($gain.Count -or $Stage -eq "gustave") "critical lightning hits that gave shock: $($gain.Count)"
    $jump = @(& $of "shock_jump"); $wrong = @($jump | Where-Object { -not $_.data.ok -or ([math]::Abs($_.data.took - $_.data.wanted) -gt 1.5 -and -not $_.data.dead) })
    Say (@($jump | Where-Object { $_.data.took -gt 0 }).Count -and -not $wrong) "jumped to neighbors: $($jump.Count) times, with a wrong amount: $($wrong.Count)"
    $fixed = @($all | Where-Object { $_.ev -like "fixed_hit_*" }); Say (-not $fixed) "jumps that the game changed or refused: $($fixed.Count)"
    $ui = @(& $of "shock_ui"); Say ($ui.Count -and -not @($ui | Where-Object { -not $_.data.icon }).Count) "shown at a health bar: $($ui.Count) times"
    $gone = @(& $of "shock_gone"); Say ($gone.Count -or $Stage -eq "gustave") "shock that ended by itself: $($gone.Count)"
    if ($Stage -eq "gustave") {
        $over = @(& $of "shock_overcharge"); Say ($over.Count -and -not @($over | Where-Object { -not $_.data.conductive -or $_.data.turns -lt 3 }).Count) "Overcharge made shock conductive: $($over.Count)"
        Say (-not $gain.Count -and -not @(& $of "shock_overload").Count) "stacks that Gustave added: $($gain.Count)"
        $later = @($jump | Where-Object { $over.Count -and $_.turn -gt $over[0].turn }); Say ($later.Count) "jumps on later turns, which plain shock wouldn't have: $($later.Count)"
        return
    }
    $cond = @(& $of "shock_conductive"); $cond += @($gain | Where-Object { $_.data.conductive }); Say ($cond.Count -or $Stage -eq "first") "Conductive Shock: $($cond.Count)"
    $stain = @(& $of "hs_second_stain"); Say ($stain.Count -and -not @($stain | Where-Object { -not $_.data.ok }).Count) "second Stain spent: $($stain.Count) "
    if ($Stage -eq "long") {
        $fire = @($jump | Where-Object { $_.turn -gt $gain[0].turn }); Say ($fire.Count) "jumps on later turns, which plain shock wouldn't have: $($fire.Count)"
        return
    }
    $over = @(& $of "shock_overload"); $rush = @(& $of "shock_rush"); Say ($over.Count) "Overloaded: $($over.Count)"; Say ($rush.Count -ge $over.Count -and $rush.Count) "Rush with it: $($rush.Count)"
    $more = @((@(& $of "shock_over_hit")) | Where-Object { $_.data.element -gt 1 -and [math]::Abs($_.data.times - 1.25) -lt 0.001 }); Say ($more.Count) "elemental hits on an overloaded one, 25 percent more: $($more.Count)"
    $crit = @(& $of "pi_burn_crit"); Say ($crit.Count -and -not @($crit | Where-Object { [math]::Abs($_.data.extra_damage - $_.data.extra_damage_before - 0.25) -gt 0.001 }).Count) "Critical Burn, 25 percent more critical damage: $($crit.Count) hits"
    $chance = @(& $of "pi_burn_chance"); Say ($chance.Count -and -not @($chance | Where-Object { -not $_.data.ok }).Count) "Critical Burn, its critical chance taken away: $($chance.Count) hits"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-shock")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    $dir = Join-Path $batch $Stage
    New-Item -ItemType Directory -Force $dir | Out-Null
    $scenario = Join-Path $dir "scenario.json"
    if ($Stage -eq "look") { Write-Looks (Join-Path $dir "looks.txt") }
    Save-Json $scenario (New-Scenario)
    $limit = 600
    Write-Host "One fight by itself, hands off."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    $shot = Get-Date
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
        Start-Sleep 1
        if (((Get-Date) - $shot).TotalSeconds -ge $(if ($Stage -eq "look") { 1 } else { 2 })) { Save-Picture $dir; $shot = Get-Date }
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
    if (-not $log) { throw "the game left no log" }
    $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    if ($Stage -eq "look") { Show-Look $ev } else { Show-Shock $ev }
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
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
