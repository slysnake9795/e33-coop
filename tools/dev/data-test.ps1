# Collects numbers for the armor system. Nothing here is a bug test: no line says OK or BAD about the mod's fights.
#   powershell -ExecutionPolicy Bypass -File data-test.ps1 -Build "...\build-NN"
# Part 1, measuring (4 launches):
#   tables   every enemy table of the game, all pictos at 8 levels, the four heroes at 13 levels with 4 ways to spend their points
#   curve    what Defense takes off a hit: the same basic attack while one stat of the enemy is changed, and the game's own formula
#   skills1, skills2   damage of the skills, same heroes, same enemy, enemies always healed
# Part 2, real fights (24 launches): twelve Act 1 fights, each with a weak and a strong setup. Heroes and enemies can die. No healing, no extra health.
#   -e33balance=0: the enemies are the game's own, without the mod's changes for four heroes. The mod's changes to hero skills stay in.
#   The enemies get the level of the area a fight belongs to, although all fights are started in Spring Meadows.
#   Before it starts, Part 1 must have shown that this works: the same Portier at levels 5, 10 and 19 has to have different health.
# -Resume "...\20261231-...-data": goes on with an earlier run, only launches without a result are played. -Only "curve,goblu-weak": only these.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [string]$Resume = "",
    [string]$Only = "",
    [int]$Seed = 1234,
    [int]$MaxTurns = 150,
    [int]$PictureEvery = 45,
    [int]$SettleSec = 8,       # after each launch, for Steam to notice that the game has closed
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
$keep = "$dll.before-data-test"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
if ($Resume -and -not (Test-Path $Resume)) { Write-Host "STOP: not found: $Resume"; exit 1 }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Save-Picture($dir) {
    try {
        $png = Join-Path $dir "tmp.png"
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        if ($img.Width -gt 1280) {
            $small = New-Object System.Drawing.Bitmap($img, 1280, [int](1280 * $img.Height / $img.Width))
            $img.Dispose(); $img = $small
        }
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}
function Read-Events($dir, $pattern) {
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $log) { return }
    Select-String -Path $log.FullName -Pattern $pattern | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }
}
function Skill($hero, $skill, $target = "") {   # a basic attack when there is not enough AP or nobody to aim at
    $a = @{ hero = $hero; type = "skill"; skill = $skill; combo = @("perfect", "success"); "else" = @{ type = "attack"; combo = @("perfect", "success") } }
    if ($target) { $a.target = $target }
    $a
}
function Asset($hero, $name) {
    $path = $(if ($hero -eq "Frey") { "Gustave/DA_Skill_Gustave" } else { "$hero/Skills/DA_Skill_$hero" })
    @{ hero = $hero; skill = "/Game/Gameplay/SkillTree/Content/${path}_$name.$(($path -split '/')[-1])_$name" }
}

# --- The plan ---------------------------------------------------------------------------------
$hit = @{ type = "attack"; combo = @("perfect", "success") }
# What the heroes know from the start.
$first = @{
    Frey = @((Skill "Frey" "Combo1_Gustave"), (Skill "Frey" "UnleashCharge"))
    Lune = @((Skill "Lune" "Immolation"), (Skill "Lune" "IceGust"))
    Maelle = @((Skill "Maelle" "Spark"), (Skill "Maelle" "Percee"), (Skill "Maelle" "OffensiveSwitch"))
    Sciel = @((Skill "Sciel" "Foretelling2"), (Skill "Sciel" "GrimPrediction"))
}
# What the strong setup learns, in this order: one more skill for each area. Maelle has room for three (six places).
$more = @{
    Frey = @(@("MarkingShot", (Skill "Frey" "MarkingShot_Gustave")), @("FromFire", (Skill "Frey" "FromFire_Gustave")), @("Powerful", (Skill "Frey" "Powerful_Gustave" "hero:Lune")), @("Strikestorm", (Skill "Frey" "StrikeStorm_Gustave")))
    Lune = @(@("EarthQuake", (Skill "Lune" "Earthquake")), @("Electrify", (Skill "Lune" "Electrify")), @("ThermalTransfer", (Skill "Lune" "ThermalTransfer")), @("Thunderfall", (Skill "Lune" "Thunderfall")))
    Maelle = @(@("NEW4_FireRise", (Skill "Maelle" "FireRise")), @("FleuretFury", (Skill "Maelle" "FleuretFury")), @("MomentumStrike", (Skill "Maelle" "MomentumStrike")))
    Sciel = @(@("new14_ShadowTargeting", (Skill "Sciel" "ShadowTargeting")), @("SearingBond", (Skill "Sciel" "SearingBond")), @("SpectralSweep", (Skill "Sciel" "SpectralSweep")), @("FortunesFury", (Skill "Sciel" "FortunesFury" "hero:Frey")))
}
$charms = @{ Frey = @("rewardingmark", "dodger"); Lune = @("healingmark", "energybreak"); Maelle = @("teamwork", "bootyhunter"); Sciel = @("sosshell", "cleansingtint") }
function New-Scenario($name, $party) {
    $added = @($party | Where-Object { $_ -in "Maelle", "Sciel" })
    [ordered]@{
        name = "data_$name"; save = "e33coop-test/REPEAT"; add_heroes = $added; party = @($party); close_pause = $true
        launch_args = @("-e33solo=1", "-e33balance=0", "-e33seed=$Seed", "-e33updates=off")
        action_delay_s = 1.0; combo_auto_success = 0; unlock_jump = $true; expect = @{ battle_end = "any" }
    }
}
$all4 = @("Frey", "Lune", "Maelle", "Sciel")
$plan = [ordered]@{}
$s = New-Scenario "tables" $all4
$s.timeout_s = 1900
$s.explore = @(@{ do = "wait"; s = 5 }, @{ do = "measure"; what = "tables"; timeout = 300; soft = $true }, @{ do = "measure"; what = "heroes"; timeout = 600; soft = $true }, @{ do = "measure"; what = "pictos"; timeout = 900; soft = $true })
$plan["tables"] = $s

function Set-Measure($s, $level, $turns, $party) {
    $s.encounter = "SM_Portier*1"; $s.enemy_level = $level; $s.max_turns = $turns; $s.timeout_s = 1300; $s.break_after = 99
    $s.immortal_heroes = $true; $s.hero_hp = 99999; $s.heal_enemies = $true; $s.enemy_hp_x = 100; $s.defense = @("dodge")
    $s.builds = @{}
    foreach ($h in $party) { $s.builds[$h] = @{ level = 12; weapon = 6; attributes = "mixed"; pictos = @() } }
}
$s = New-Scenario "curve" @("Frey", "Lune")
Set-Measure $s 10 80 @("Frey", "Lune")
$s.defense_curve = $true; $s.actions = @(, $hit); $s.defense = @("fail")
$plan["curve"] = $s
$n = 0
foreach ($set in "skills1", "skills2") {
    $s = New-Scenario $set $all4
    $level = $(if ($n -eq 0) { 19 } else { 5 })
    Set-Measure $s $level 75 $all4
    $s.hero_ap = 9
    $learn = @(); $acts = @()
    if ($n -eq 0) {
        foreach ($h in $all4) {
            $acts += @{ hero = $h; type = "attack"; combo = @("perfect", "success") }
            $acts += $first[$h]
            foreach ($m in $more[$h]) { $learn += Asset $h $m[0]; $acts += $m[1] }
        }
    } else {
        foreach ($h in $all4) { $acts += @{ hero = $h; type = "attack"; combo = @("perfect", "success") } }
        foreach ($m in "PerfectBreak", "PerfectRecovery") { $learn += Asset "Frey" $m }
        $acts += (Skill "Frey" "PerfectBreak_Gustave"), (Skill "Frey" "PerfectRecovery_Gustave" "self"), (Skill "Frey" "Combo1_Gustave")
        foreach ($m in "Wildfire", "EarthSpike", "Mayhem") { $learn += Asset "Lune" $m }
        $acts += (Skill "Lune" "Wildfire"), (Skill "Lune" "RockSlide"), (Skill "Lune" "Mayhem")
        $learn += Asset "Maelle" "NEW13_Payback"
        $acts += (Skill "Maelle" "Payback"), (Skill "Maelle" "Spark"), (Skill "Maelle" "Percee")
        $acts += (Skill "Sciel" "Foretelling2"), (Skill "Sciel" "GrimPrediction")
    }
    $s.learn = $learn; $s.actions = $acts
    $plan[$set] = $s
    $n++
}
$measuring = @("curve", "skills1", "skills2")

# Levels: guides for Act 1 (what players have there). gear: level of the weapon and the pictos in the strong setup, a guess.
$areas = @{ SM = @{ gear = 2; low = 1; know = 1; party = @("Frey", "Lune") }; FW = @{ gear = 4; low = 2; know = 2; party = @("Frey", "Lune", "Maelle") }; AS = @{ gear = 6; low = 3; know = 3; party = @("Frey", "Lune", "Maelle") }
            EN = @{ gear = 8; low = 5; know = 4; party = $all4 }; SC = @{ gear = 9; low = 6; know = 4; party = $all4 } }
$fights = @(
    @("lanceliers", "SM", 3, "SM_Lancelier*2"), @("portier-group", "SM", 3, "SM_Portier*1Lancelier*1Volester*1"), @("eveque", "SM", 4, "SM_Eveque*1"), @("chromatic-lancelier", "SM", 5, "SM_Lancelier_Alpha"),
    @("bruler-group", "FW", 8, "GO_Bruler*1Cruler*1_Demineur*1"), @("goblu", "FW", 9, "GO_Goblu"),
    @("sakapatates", "AS", 12, "AS_PotatoBagRanger*1PotatobagMage*1"), @("ultimate-sakapatate", "AS", 13, "AS_PotatoBag_Boss"),
    @("francois", "EN", 17, "EN_Francois"),
    @("cultists", "SC", 19, "SC_CultistDualSword*1_FlyingCultist*1_HeavyCultist*1"), @("chromatic-hexga", "SC", 19, "SC_Hexga_Alpha*1"), @("lampmaster", "SC", 20, "SC_LampMaster"))
foreach ($f in $fights) {
    $area = $areas[$f[1]]
    foreach ($how in "weak", "strong") {
        $strong = $how -eq "strong"
        $s = New-Scenario "$($f[0])_$how" $area.party
        $s.encounter = $f[3]; $s.enemy_level = $f[2]; $s.max_turns = $MaxTurns; $s.timeout_s = 1300
        $s.defense = @("parry", "fail", "dodge", "fail")   # half of the hits land, the same way in every fight
        $s.builds = @{}; $learn = @(); $acts = @()
        foreach ($h in $area.party) {
            $s.builds[$h] = @{ level = $(if ($strong) { $f[2] + 2 } else { [math]::Max(2, $f[2] - 2) }); weapon = $(if ($strong) { $area.gear } else { $area.low })
                attributes = $(if ($strong) { "damage" } else { "mixed" }); pictos = @($(if ($strong) { $charms[$h] })); picto_level = $area.gear }
            $acts += $first[$h]
            if ($strong) { for ($k = 0; $k -lt $area.know -and $k -lt $more[$h].Count; $k++) { $learn += Asset $h $more[$h][$k][0]; $acts += $more[$h][$k][1] } }
        }
        if ($learn) { $s.learn = $learn }
        $s.actions = $acts
        $plan["$($f[0])-$how"] = $s
    }
}
$names = @($plan.Keys)
if ($Only) { $names = @($Only.Split(",") | ForEach-Object { $_.Trim() }); foreach ($x in $names) { if (-not $plan.Contains($x)) { Write-Host "STOP: no launch called $x"; exit 1 } } }

# --- The launches -----------------------------------------------------------------------------
$batch = $(if ($Resume) { (Get-Item $Resume).FullName.TrimEnd('\') } else { Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-data") })
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Append | Out-Null } catch { }
# The PC must not fall asleep in the middle. Only as long as this window runs.
try { $awake = Add-Type -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);' -Name Awake -Namespace E33 -PassThru; $awake::SetThreadExecutionState([uint32]2147483651) | Out-Null } catch { Write-Host "Could not keep the PC awake, please check that it doesn't go to sleep by itself." }
$back = $false
$lost = 0
$gate = -not ($names | Where-Object { $_ -in $measuring })   # with -Only for fights alone: nothing to compare
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $i = 0
    foreach ($name in $names) {
        $i++
        $dir = Join-Path $batch $name
        $res = Join-Path $dir "result.json"
        if (-not $gate -and $name -ne "tables" -and $name -notin $measuring) {
            $hp = [ordered]@{}
            foreach ($m in $measuring) {
                $e = @(Read-Events (Join-Path $batch $m) '"ev":"fight_summary"') | Select-Object -First 1
                if ($e) { $hp[$m] = [math]::Round([double]@($e.data.enemies)[0].max_hp) }
            }
            Write-Host "Health of the same enemy at level 10, 19 and 5: $(@($hp.Keys | ForEach-Object { "$_ $($hp[$_])" }) -join ', ')"
            if ($hp.Count -lt 2 -or @($hp.Values | Sort-Object -Unique).Count -lt $hp.Count) {
                Write-Host "STOP: the levels of the enemies did not change, or could not be read. The fights would show wrong numbers, so they are not played. Send me the file below, it shows why."
                break
            }
            $gate = $true
        }
        if (Test-Path $res) { Write-Host "[$i of $($names.Count)] ${name}: played before"; continue }
        if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario $plan[$name]
        Write-Host "[$i of $($names.Count)] $name, $(Get-Date -Format 'HH:mm')"
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
        $limit = [int]$plan[$name].timeout_s + 120
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 2
            if (((Get-Date) - $shot).TotalSeconds -ge $PictureEvery) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        if (-not (Test-Path $res)) {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   no result (crash, freeze or too long). Crash files copied: $($dmp.Count)"
            $lost++
            if ($lost -ge 3) { Write-Host "STOP: three launches in a row without a result."; break }
            continue
        }
        $lost = 0
        $why = (Get-Content $res -Raw | ConvertFrom-Json).reason
        $e = @(Read-Events $dir '"ev":"fight_summary"') | Select-Object -First 1
        if ($name -eq "tables") { Write-Host "   $why, $(@(Get-ChildItem $dir -Filter 'data_*.jsonl').Count) files with numbers" }
        elseif (-not $e) { Write-Host "   no fight: $why" }
        elseif ($name -in $measuring) { Write-Host "   measured, $($e.data.turns) turns ($why)" }
        else {
            $end = $(if ($e.data.result -lt 0) { "not over after $($e.data.turns) turns" } else { "over in $($e.data.turns) turns, $($e.data.rounds) rounds" })
            $down = @($e.data.heroes | Where-Object { $_.fell }).Count
            Write-Host "   $end. Best hero turn took $($e.data.hero_best_turn.pct)% of an enemy's health, best enemy turn $($e.data.enemy_best_turn.pct)% of a hero's. Heroes that fell: $down of $(@($e.data.heroes).Count)"
        }
    }
} catch {
    Write-Host "The test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
    try { $awake::SetThreadExecutionState([uint32]2147483648) | Out-Null } catch { }
}
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "No zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
