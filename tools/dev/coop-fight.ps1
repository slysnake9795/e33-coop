# Two-player fight tested on one PC, without a second player:
#   1. host:  the game hosts the fight; fakepeer.exe plays Lune and records everything the host sends
#   2. fixed: the game joins that same recorded fight as Lune's player; the enemy is pushed into the wrong phase on purpose
#   3. off:   same as 2 with the enemy state sync turned off (-e33enemystate=0), to see the bug
#   powershell -ExecutionPolicy Bypass -File coop-fight.ps1
# In 2 every enemy turn should show the same number of hits as in 1.
# -ClientSet must only use turns of heroes: the fix acts at the start of the next turn. On an enemy turn the attack really differs,
# and fakepeer.exe, unlike a real host, then waits forever for the missing defenses (seen 2026-12-28, turn 11).
# Each hero skips every fourth turn (13 and 14 here): a hit would make the enemy change phase by itself and hide the test.
# -Popup 20: tutorial popup test. One side reads a popup for 20 seconds, the other must wait. Five launches: host, fixed and joinreads with
# the popup pause, hostoff and off without it (-e33tutorialpause=0). In host the game keeps its first popup open, then the stand-in player
# "reads" during a boss turn (from turn 5). In fixed the game joins that fight, closes its own popup at once and must wait for the
# host's. In joinreads (same recording) it keeps its own first popup open. Any key or click closes a popup: each stage prints how
# long the popups stayed open and when the keyboard or mouse was used (input.txt).
# -Status: statuses test. The host gets extra statuses the joining player does not have (burn put on the boss by Gustave, slow), and the
# joining player's own statuses are broken on purpose (one removed, one added, the burn weakened and blamed on Lune). In fixed the mod must
# put everything back at the start of the next turn; off (-e33buffdetail=0) shows the old behaviour. Change the list with -HostStatus
# and -ClientStatus: turn:unit:name:stacks:turns:source[:edit], or turn:unit:name:remove (unit: H0 Lune, H2 Gustave, E0 first enemy).
# Each acts at the first hero turn from that number.
# -Pictos: pictos test, no special save needed. Gustave gets 89 pictos (not More4ApDamageBonus: it eats 4 AP a turn, so he could not afford his shots and skills) and Lune 47 (sets seen on real late-game heroes, without the ones
# made for another hero). host and fixed start with the same ones and must play the same fight; in bare the joining player starts without
# any, and the mod must give them all before the fight starts. The boss has -BossHealth times its health, refilled every turn
# and before a hit when it is low, or it would die too soon. Heroes use skills, the gun and basic attacks, and parry, dodge or miss by a fixed plan.
# -Weak: weak points, revives and low-health pictos, in one short fight. Every gunshot aims at a weak point of an enemy (each open one in turn).
# On each enemy turn one hero takes the hits with 80%, 55% or 1% of the health and no shield, the other dodges. The first death of
# each hero is undone by a picto; after the next ones the test raises the hero 3 turns later. From turn 8 one weak point is switched off on the joining side only: the mod must put it back (one "parts" line).
# -Weak -Full: the same fight with every picto of -Pictos on top, in three launches: host, some (every third picto missing on the joining side)
# and bare (none there). The mod must give the missing ones before the fight, in the host's order.
# If the host's launch crashes in these tests, the others are skipped and the game's crash file is copied into the zip.
# Needs the save copied by repeat-fight.ps1 (SaveGames\e33coop-test\REPEAT.sav) and fakepeer.exe (CI artifact e33coop-tools)
# anywhere under this script's folder. Close the game first; Steam open.
param(
    [string]$Encounter = "AS_PotatoBag_Boss",
    [string]$EnemyHP = "4:85,8:70",     # host only: the joining player gets it through the normal sync
    [string]$ClientSet = "6:CurrentPhase=1+IsInShieldMode=1+ShouldEnterPhase1=1,13:CurrentPhase=0+IsInShieldMode=0+ShouldEnterPhase1=0",
    [string]$HostKick = "",             # host only, turn:spot (hero erased) or turn:spot:back, e.g. "6:2,14:2:back". Acts on another hero's turn
    [string]$ClientKick = "",           # same, joining player only
    [string]$Defeat = "",               # abandon | reserve | retry: Lune, alone with 1 HP, loses; the host answers the defeat screen, the joining game must follow
    [int]$Popup = 0,                    # seconds a tutorial popup stays open (see above)
    [switch]$Status,                    # statuses test (see above)
    [string]$HostStatus = "3:E0:Burn:3:6:H2,9:E0:Slow:1:3:H0",
    [string]$ClientStatus = "5:H0:Powerless:remove,5:H2:Defenseless:1:3:E0,6:E0:Burn:1:2:H0:edit",
    [switch]$Pictos,                    # pictos test (see above)
    [string]$GustavePictos = "1stAttackBoost,25PercentMoreDamageOnBurnEnemies,AP+1TurnStart,APDiscount,APOnBurn,APOnPowerful,APOnRush,APx2,AegisOnRes,AlternatingCritical,ApplyShieldOnDamageReceived,AutoAPowerful,AutoDispelEnergy,BaseShield,BeneficialContamination,BreakShot,BurnDurationIncrease,BurningMark,Cheater,ComboAttackC,ConfidentFighter,CriticalMoment,DefenslessStrike,DispelOnAPConsume,DoubleBurn,DoubleHit,DoubleMark,DoubleThird,FasterThanStrong,Feint,FirstLife,FreeAimBurnShot,FreeAimDamage+25,FreeAimEnergy,FreeAimMarkingShot,FreeAimPowerful,FreeAimShell,FreeAimSpeed,Frenzy,GRadientTint,GlassCanon,GradientBreak,GradientMark,GradientOnBuff,GradientOnBurn,GradientOnCrit,GradientOnStun,GradientOvercharge,GradientStacker,GradientWeakness,Immaculate,InMediasRes,InflictMarkIfLess4Ap,InitialApA,InitialApB,InitialApD,Initiative,LastStand,LastStandCritical,LightDamageBurn,LongerShell,Overpowered,PowerDodgeCombo,PowerfulMark,PowerfulOnShell,PowerfulShield,ReviveOnce,ReviveParadox,Roulette,RushOnPowerful,ShieldingDeath,SlowingAttack,Sniper,SoloFighter,SosRush,SosShell,Stand,StayMarked,StunBoost,Teamwork,TriggerHappy,Versatile,Warming,greaterDefenseless,greaterPowerful,greaterShell,greaterSlow,greaterSpeed,rewardingMark",
    [string]$LunePictos = "25PercentMoreDamagewhenCharacterInverted,AP+1TurnStart,APx2,AegisOnRes,AlternatingCritical,ApplyShieldOnDamageReceived,AutoShell,BaseAttackToDarkStain,BaseShield,BurningDeath,Cheater,CleasLife,ConfidentFighter,Dodger,DoubleThird,Feint,FirstLife,Frenzy,GlassCanon,GradientOvercharge,IDontNeedShield,Immaculate,InitialApA,InitialApB,Initiative,LastStand,LongerShell,NoOverchargeSkillBuff,Overpowered,PowerDodgeCombo,PowerfulOnShell,PowerfulShield,ProtectiveDeath,ReviveCheer,ReviveOnce,ReviveWithPower,Roulette,Shortcut,SosPower,SosShell,Stains_ConsumeFourDarkStainsDMG+OnSkills,Survive1HP,Tainted,Teamwork,Warming,greaterPowerful,greaterShell",
    [switch]$Weak,                      # weak points, revives and low-health pictos (see above)
    [string]$WeakGustave = "AegisOnRes,ApplyShieldOnDamageReceived,BreakShot,CriticalMoment,FreeAimBurnShot,FreeAimDamage+25,FreeAimEnergy,FreeAimMarkingShot,LastStand,LastStandCritical,ReviveOnce,ReviveParadox,ShieldingDeath,Sniper,SoloFighter,SosRush,SosShell,Teamwork,TriggerHappy",
    [string]$WeakLune = "AegisOnRes,ApplyShieldOnDamageReceived,BurningDeath,CleasLife,LastStand,ProtectiveDeath,ReviveCheer,ReviveOnce,ReviveWithPower,SosPower,SosShell,Survive1HP,Teamwork",
    [switch]$Full,                      # -Weak with every picto of -Pictos on top, and a third launch where the joining player has none: the mod must give them all
    [string]$LowPlan = "Frey:80,Lune:80,Frey:55,Lune:55,Frey:80,Lune:1,Lune:80,Frey:1",   # -Weak: who is hit on each enemy turn, with what % of health
    [int]$PartFlip = 8,                 # -Weak: turn from which one weak point is switched off on the joining side
    [int]$BossHealth = 10000,           # -Pictos: the boss gets this many times its health
    [int]$BreakAfter = 3,               # -Pictos: the boss must take this many turns before it can be broken (again), or it stays stunned all fight
    [string]$RemoteHero = "Lune",
    [string]$Skill = "",                # Hero:SkillID, e.g. Lune:ThunderFall. Give that hero to the host (-RemoteHero another one)
    [string]$SaveName = "REPEAT",       # SaveGames\e33coop-test\<name>.sav
    [string]$ExtraArgs = "",            # added to every stage, comma-separated, e.g. -e33enginerand=0
    [int]$MaxTurns = 16,
    [int]$Seed = 1234,
    [int]$TimeoutSec = 600,
    [string]$Stages = "host,fixed,off",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$FakePeer = "",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
if (-not (Test-Path (Join-Path $Saves "e33coop-test\$SaveName.sav"))) { Write-Host "STOP: e33coop-test\$SaveName.sav not found (repeat-fight.ps1 makes REPEAT.sav)."; exit 1 }
if (-not $FakePeer) { $FakePeer = Get-ChildItem $PSScriptRoot -Recurse -Filter "fakepeer.exe" | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { $_.FullName } }
if (-not $FakePeer) { Write-Host "STOP: fakepeer.exe not found under $PSScriptRoot"; exit 1 }

if ($Popup) {
    if (-not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "host,fixed,joinreads,hostoff,off" }
    if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 900 }
}
if ($Weak) {
    $Pictos = $true
    if ($Full) {
        $GustavePictos = (("$GustavePictos,$WeakGustave").Split(",") | Sort-Object -Unique) -join ","
        $LunePictos = (("$LunePictos,$WeakLune").Split(",") | Sort-Object -Unique) -join ","
    } else { $GustavePictos = $WeakGustave; $LunePictos = $WeakLune }
    if (-not $PSBoundParameters.ContainsKey("Encounter")) { $Encounter = "SM_Portier*1Lancelier*1Volester*1" }
    if (-not $PSBoundParameters.ContainsKey("RemoteHero")) { $RemoteHero = "Frey" }
    if (-not $PSBoundParameters.ContainsKey("MaxTurns")) { $MaxTurns = 29 }
    if (-not $PSBoundParameters.ContainsKey("Stages")) { $Stages = $(if ($Full) { "host,some,bare" } else { "host,fixed" }) }
}
if ($Pictos) {
    if (-not $PSBoundParameters.ContainsKey("Stages") -and -not $Weak) { $Stages = "host,fixed,bare" }
    if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 1200 }
}
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-coop")
New-Item -ItemType Directory -Force $batch | Out-Null
$plan = @(@{ type = "attack"; target = 0 }) * 3 + @(@{ type = "skip" })
if ($Skill) {   # attacks until there is enough AP for the skill
    $h, $id = $Skill.Split(":")
    $plan = @(@{ hero = $h; type = "skill"; skill = $id; combo = @("success"); "else" = @{ type = "attack"; target = 0 } }, @{ hero = $RemoteHero; type = "attack"; target = 0 })
}
# No BOM: the mod's JSON reader gets the raw bytes.
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }
function Read-Kick([string]$text) {
    @($text.Split(",") | Where-Object { $_ } | ForEach-Object { $p = $_.Split(":"); @{ turn = [int]$p[0]; spot = [int]$p[1]; back = ($p.Count -gt 2) } })
}
function Read-Set([string]$text) {
    @($text.Split(",") | Where-Object { $_ } | ForEach-Object {
        $p = $_.Split(":")
        @{ turn = [int]$p[0]; fields = @($p[1].Split("+") | ForEach-Object { $kv = $_.Split("="); @{ name = $kv[0]; value = [int]$kv[1] } }) }
    })
}

function Read-Status([string]$text) {
    @($text.Split(",") | Where-Object { $_ } | ForEach-Object {
        $p = $_.Split(":")
        if ($p[3] -eq "remove") { @{ turn = [int]$p[0]; unit = $p[1]; buff = $p[2]; do = "remove" } }
        else { @{ turn = [int]$p[0]; unit = $p[1]; buff = $p[2]; stacks = [int]$p[3]; turns = [int]$p[4]; source = "$($p[5])"; do = $(if ($p.Count -gt 6) { $p[6] } else { "add" }) } }
    })
}

# Time of the last key press or mouse move (system ticks), 0 if unknown. A controller does not count.
try { Add-Type -Namespace E33 -Name Idle -MemberDefinition '[StructLayout(LayoutKind.Sequential)] public struct LII { public uint cbSize; public uint dwTime; } [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref LII p); public static uint Last() { LII l = new LII(); l.cbSize = 8; GetLastInputInfo(ref l); return l.dwTime; }' } catch { }
function Get-LastInput { try { [E33.Idle]::Last() } catch { 0 } }

$hostCrashed = $false
foreach ($stage in $Stages.Split(",")) {
    if ($hostCrashed) { Write-Host "Stage '$stage' skipped: the host's launch crashed, there is no full fight to replay."; continue }
    $dir = Join-Path $batch $stage
    New-Item -ItemType Directory -Force $dir | Out-Null
    $isHost = $stage -like "host*"
    $off = $stage -like "*off"
    $rec = Join-Path $batch $(if ($Popup -and $off) { "hostoff\recording.jsonl" } else { "host\recording.jsonl" })
    $sc = [ordered]@{
        name = "coop_$stage"; save = "e33coop-test/$SaveName"; encounter = $Encounter
        timeout_s = ($TimeoutSec - 60); action_delay_s = 1.5; combo_auto_success = 0; immortal_heroes = $true
        actions = $plan; defense = @("dodge")
        expect = @{ battle_end = "any" }
    }
    if ($isHost) {
        # The host goes further than the joining player, so that the recording never ends first.
        $sc.max_turns = $MaxTurns + 3; $sc.wait_players = 1
        $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33owners=${RemoteHero}:1", "-e33seed=$Seed", "-e33updates=off")
        $sc.enemy_hp = @($EnemyHP.Split(",") | Where-Object { $_ } | ForEach-Object { $p = $_.Split(":"); @{ turn = [int]$p[0]; pct = [double]$p[1] } })
        $sc.kicks = @(Read-Kick $HostKick)
        $script = Join-Path $dir "fakeclient.json"
        Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
            actions = $(if ($Skill) { ,@(@{ type = "attack" }) } else { @(@{ type = "attack" }) * 3 + @(@{ type = "skip" }) }); defense = @("dodge") })
        $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $rec)
    } else {
        if (-not (Test-Path $rec)) { Write-Host "STOP: no recording from the host stage."; exit 1 }
        $sc.max_turns = $MaxTurns
        $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off")
        if ($off -and -not $Popup) { $sc.launch_args += "-e33enemystate=0" }
        $sc.enemy_set = @(Read-Set $ClientSet)   # @(): a single entry must stay a list
        $sc.kicks = @(Read-Kick $ClientKick)
        $peerArgs = @("host", "--port", "7777", "--replay", $rec)
        if ($Defeat) { $peerArgs += @("--paced", "1") }   # the defeat screen takes time: answers at the recorded pace, not all at once
    }
    if ($Defeat) {
        # Same steps as tests/scenarios/p3_defeat_*. retry needs an enemy of the map: a fight started by the test has no "Retry".
        $sc.immortal_heroes = $false; $sc.enemy_hp = @(); $sc.enemy_set = @(); $sc.max_turns = 30; $sc.actions = @(@{ type = "skip" }); $sc.defense = @("fail")
        $sc.party = @("Lune"); $sc.setup = @{ Lune = @{ hp = 1; shield = 0 } }; $sc.expect = @{ hero_deaths = ">=1" }
        $lose = @{ do = "defeat"; reserve = $(if ($Defeat -eq "reserve") { "yes" } else { "no" }); choice = $(if ($Defeat -eq "retry") { "retry" } else { "abandon" }); after_s = 3; timeout = 120 }
        $follow = @{ do = "defeat"; choice = "follow"; timeout = 150 }
        $world = @{ do = "wait_world"; s = 5; timeout = 150 }
        $last = @{ do = "wait"; s = 20 }   # the host stays: its goodbye would send the joining game to the main menu
        if ($isHost) {
            $sc.wait_players = 0
            $giveup = @{ do = "defeat"; reserve = "no"; choice = "abandon"; after_s = 3; timeout = 120 }
            $sc.explore = @(switch ($Defeat) {
                "abandon" { @{ do = "trigger"; players = 1 }; $lose; $world; $last }
                "reserve" { @{ do = "trigger"; players = 1 }; $lose; @{ do = "battle"; timeout = 200 }; $last; $last }
                "retry" { $sc.Remove("encounter"); $sc.Remove("party"); @{ do = "wait"; s = 3 }; @{ do = "set_party"; party = @("Lune") }; @{ do = "wait"; s = 3 }
                          @{ do = "world_battle"; players = 1 }; $lose; @{ do = "battle"; timeout = 200 }; $giveup; $world; $last }
            })
            Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); session = $true
                actions = @(@{ type = "skip" }); defense = @("fail") })
        } else {
            $sc.explore = @(switch ($Defeat) {
                "abandon" { @{ do = "battle"; timeout = 200 }; $follow; $world }
                "reserve" { @{ do = "battle"; timeout = 200 }; $follow; @{ do = "battle"; timeout = 200 }; @{ do = "wait"; s = 10 } }
                "retry" { $sc.Remove("encounter"); $sc.Remove("party"); @{ do = "battle"; timeout = 200 }; $follow; @{ do = "battle"; timeout = 200 }; $follow; $world }
            })
        }
    }
    if ($Status) {
        $sc.enemy_set = @(); $sc.enemy_hp = @()
        $sc.statuses = @(Read-Status $(if ($isHost) { $HostStatus } else { $ClientStatus }))
        $sc.expect.statuses_not_set = "0"
        if (-not $isHost) { $sc.expect.raw_hash_diffs = ">=1"; $sc.expect.repair_failures = "0" }
        if ($off) { $sc.launch_args = @($sc.launch_args | Where-Object { $_ -ne "-e33enemystate=0" }) + "-e33buffdetail=0" }
    }
    if ($Pictos) {
        $sc.enemy_set = @(); $sc.enemy_hp = @(); $sc.heal_enemies = $true
        if ($stage -ne "bare") {
            $sc.pictos = @{ Frey = @($GustavePictos.Split(",")); Lune = @($LunePictos.Split(",")) }
            $sc.expect.pictos_not_given = "0"
        }
        # "bare": the joining player has none. "some": every third picto is missing. The mod must give the same ones, in the same order.
        if ($stage -eq "some") { foreach ($h in "Frey", "Lune") { $i = 0; $sc.pictos[$h] = @($sc.pictos[$h] | Where-Object { ($i++) % 3 -ne 1 }) } }
        # A real fight. Every hero turn: one or two gunshots (1 AP each), then a skill if the turn started with enough AP ("ap": shots plus
        # skill), else a basic attack to earn some. AP is never topped up by the test. One defense plan per boss turn: parry all, dodge then
        # parry, dodge all, parry all, one hit missed. Both sides must get exactly the same lists.
        $sc.enemy_hp_x = $BossHealth; $sc.break_after = $BreakAfter
        $defPlan = @(@("parry"), @("dodge", "parry"), @("dodge"), @("parry"), @("parry", "fail", "dodge")) | ForEach-Object { ,@($_) }
        $good = @("perfect", "success"); $mixed = @("success", "fail", "perfect")
        $poor = @{ type = "freeaim"; ap = 1; shots = 1; target = "enemy:0"; then = @{ type = "attack" }; "else" = @{ type = "attack" } }
        $acts = @(@("Frey", 2, "Combo1_Gustave", 3, $good), @("Frey", 1, "UnleashCharge", 4, $good), @("Frey", 1, "Combo1_Gustave", 3, $mixed),
                  @("Lune", 2, "Immolation", 2, $good), @("Lune", 1, "IceGust", 4, $good), @("Lune", 1, "Immolation", 2, $mixed), @("Lune", 2, "IceGust", 4, $mixed) | ForEach-Object {
            @{ hero = $_[0]; type = "freeaim"; ap = $_[1] + $_[3]; shots = $_[1]; target = "enemy:0"; then = @{ type = "skill"; skill = $_[2]; combo = $_[4] }; "else" = $poor } })
        if ($Weak) {
            # Two shots when there is AP for it: more weak points tried.
            $poor.parts = $true; $one = $poor.Clone(); $poor.ap = 2; $poor.shots = 2; $poor["else"] = $one
            foreach ($x in $acts) { $x.parts = $true }
            $sc.immortal_heroes = $false
            $low = @($LowPlan.Split(",") | ForEach-Object { $p = $_.Split(":"); @{ hero = $p[0]; pct = [double]$p[1] } })
            $sc.hero_low = $low
            if (-not $isHost) { $sc.part_flip = $PartFlip }
        }
        $sc.actions = $acts; $sc.defense_turns = @($defPlan)
        # fakepeer.exe knows the class (Noah), not the name (Frey): it only gets its own hero's actions, without a name.
        $mine = @($acts | Where-Object { $_.hero -eq $RemoteHero } | ForEach-Object { $c = $_.Clone(); $c.Remove("hero"); $c })
        if ($isHost) { Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); actions = $mine; defense_turns = @($defPlan); hero_low = @(if ($Weak) { $low | ForEach-Object { $_.hero.Replace("Frey", "Noah") } }) }) }
        if (-not $isHost) { $sc.expect.repair_failures = "0"; if ($stage -in "bare", "some") { $sc.expect.start_pictos_added = ">=1"; $sc.expect.start_pictos_failed = "0" } }
    }
    if ($Popup) {
        # Heroes with a lot of HP: without the fix, the reading player takes every hit.
        $sc.hero_hp = 99999
        $sc.tutorial_hold = @(if ($isHost -or $stage -eq "joinreads") { @{ n = 1; s = $Popup } })
        $sc.expect.tutorials_opened = ">=1"
        $sc.expect.remote_pauses_applied = $(if ($off) { "0" } elseif ($stage -eq "joinreads") { "any" } else { ">=1" })   # joinreads: both read at the same time
        if ($off) { $sc.launch_args += "-e33tutorialpause=0" }
        if ($isHost) {
            $fake = [ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
                actions = @(@{ type = "attack" }) * 3 + @(@{ type = "skip" }); defense = @("dodge"); reading = @{ from_turn = 5; s = $Popup; share = (-not $off) } }
            Save-Json $script $fake
        } elseif (-not $Defeat) { $peerArgs += @("--paced", "1") }   # the host's 20 seconds of reading must last 20 seconds here too
    }
    $peerArgs += @("--timeout", "$TimeoutSec", "--log", (Join-Path $dir "fakepeer.jsonl"))
    if ($ExtraArgs) { $sc.launch_args += $ExtraArgs.Split(",") }
    $scenario = Join-Path $dir "scenario.json"
    Save-Json $scenario $sc

    # A leftover one would keep the port.
    Get-Process "fakepeer" -ErrorAction SilentlyContinue | Stop-Process -Force
    $peer = $null
    if (-not $isHost) { $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
    Write-Host "Stage '$stage': starting the game. Hands off until it closes by itself."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; if ($peer) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }; exit 1 }
    if ($isHost) { $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
    $gameDir = if ($game.Path) { Split-Path $game.Path }
    $input0 = Get-LastInput
    $touched = @()
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) {
        Start-Sleep 2
        $i1 = Get-LastInput
        if ($i1 -ne $input0) { $input0 = $i1; $touched += (Get-Date -Format "HH:mm:ss") }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "Stage '$stage': still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep 8   # let Steam notice that the game has closed, and the fake player finish its file
    if (-not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
    $res = Join-Path $dir "result.json"
    if (-not (Test-Path $res)) {
        # A crash: the game's crash file goes in the zip too.
        if (-not $gameDir) { $gameDir = Join-Path (Split-Path $SteamExe) "steamapps\common\Expedition 33\Sandfall\Binaries\Win64" }
        $dmp = @(Get-ChildItem (Join-Path $gameDir "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Write-Host "   crash files copied: $($dmp.Count)"
        if ($isHost -and ($Weak -or $Pictos)) { $hostCrashed = $true }
    }
    Write-Host ("Stage '$stage' done. " + $(if (Test-Path $res) { (Get-Content $res -Raw | ConvertFrom-Json).reason } else { "No result written (crash, freeze or timeout)." }))
    if ($Popup) {
        [IO.File]::WriteAllText((Join-Path $dir "input.txt"), ($touched -join "`r`n"))
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if ($log) {
            $read = @(Select-String -Path $log.FullName -Pattern '"ev":"coop_tutorial".*"open":false.*"read_s":([0-9.]+)' | ForEach-Object { [math]::Round([double]::Parse($_.Matches[0].Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture), 1) })
            Write-Host "   popups stayed open (s): $($read -join ', ')"
            if (($isHost -or $stage -eq "joinreads") -and ($read.Count -eq 0 -or $read[0] -lt ($Popup - 1))) { Write-Host "   BAD the first popup should have stayed open $Popup s" }
        }
        Write-Host "   keyboard or mouse used: $(if ($touched) { "$($touched.Count) times, from $($touched[0]) to $($touched[-1])" } elseif ($input0) { 'no' } else { 'unknown' })"
    }
    if ($Popup -and (Test-Path $res)) { (Get-Content $res -Raw | ConvertFrom-Json).checks | Where-Object { $_.name -in "tutorials_opened", "remote_pauses_applied" } | ForEach-Object { Write-Host "   $(if ($_.ok) { 'OK ' } else { 'BAD' }) $($_.name): expected $($_.expected), got $($_.actual)" } }
    if ($Status -or $Pictos) {
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if ($log) {
            Select-String -Path $log.FullName -Pattern '"ev":"tr_status"' | ForEach-Object { $e = $_.Line | ConvertFrom-Json; Write-Host "   $(if ($e.data.ok) { 'OK ' } else { 'BAD' }) turn $($e.turn): $($e.data.do) $($e.data.buff) on $($e.data.unit) $($e.data.err)" }
            Select-String -Path $log.FullName -Pattern '"ev":"tr_pictos"' | ForEach-Object { $e = $_.Line | ConvertFrom-Json; Write-Host "   $(if ($e.data.given -eq $e.data.wanted) { 'OK ' } else { 'BAD' }) $($e.data.hero): $($e.data.given) of $($e.data.wanted) pictos given $($e.data.failed)" }
            if ($Pictos -and $stage -ne "bare" -and -not (Select-String -Path $log.FullName -Pattern '"ev":"tr_pictos"' -Quiet)) { Write-Host "   BAD no pictos were given" }
            if ($Pictos) {
                $n = { param($p) @(Select-String -Path $log.FullName -Pattern $p).Count }
                Write-Host "   played: $(& $n '"ev":"(tr_action|coop_remote_action)".*"(type|action)":5,') skills, $(& $n '"ev":"(tr_free_aim".*"step":"start"|coop_free_aim_start")') gun turns, $(& $n '"ev":"(tr_action|coop_remote_action)".*"(type|action)":1,') basic attacks, $(& $n '"ev":"coop_defense_(local|imposed)".*"result":1[,}]') parries, $(& $n '"ev":"coop_defense_(local|imposed)".*"result":[23][,}]') dodges, $(& $n '"ev":"coop_defense_(local|imposed)".*"result":0[,}]') hits taken"
                $boss = & $n '"ev":"coop_turn_begin".*"actor_kind":1'
                $hits = & $n '"ev":"coop_defense_(local|imposed)"'
                Write-Host "   $(if ($hits) { 'OK ' } else { 'BAD' }) boss: $boss turns, broken $(& $n '"ev":"tr_enemy_broken"') times, $hits hits on the heroes"
                $lost = & $n '"ev":"coop_free_aim_shots_lost"'; $miss = & $n '"ev":"coop_free_aim_replay_miss"'
                Write-Host "   $(if ($lost + $miss) { 'BAD' } else { 'OK ' }) replayed gunshots: $lost turns with lost shots, $miss missed here only, $(& $n '"ev":"coop_free_aim_retry"') aimed again"
                if ($stage -in "bare", "some") {
                    Write-Host "   $(if ((& $n '"ev":"coop_start_pictos".*"match":true,"added":[1-9].*"failed":0') -ge 2) { 'OK ' } else { 'BAD' }) the mod gave the missing pictos to both heroes before the fight, in the same order as the host"
                }
                if (-not $isHost) {
                    $fixes = @(Select-String -Path $log.FullName -Pattern '"ev":"coop_resync"' | ForEach-Object { if ($_.Line -match '"turn":(\d+)') { $Matches[1] } })
                    Write-Host "   turns the mod had to correct: $($fixes.Count)$(if ($fixes) { ' (turn ' + ($fixes -join ', ') + ')' })"
                }
                if (-not $isHost) { Write-Host "   status that arrived just before a turn change, kept by the mod: $(& $n '"ev":"coop_early_buffs_kept"')" }
                if ($Weak) {
                    $own = @(Select-String -Path $log.FullName -Pattern '"ev":"coop_free_aim_part".*"sent":true').Count
                    $diff = & $n '"ev":"coop_free_aim_part_differs"'
                    Write-Host "   $(if ($own) { 'OK ' } else { 'BAD' }) weak points hit by this player: $own of $(& $n '"ev":"tr_aim_part"') shots aimed at one"
                    Write-Host "   $(if ($diff) { 'BAD' } else { 'OK ' }) replayed shots that hit another part than for the shooter: $diff"
                    $lowN = & $n '"ev":"tr_low"'; $deaths = & $n '"ev":"tr_death".*"who":"BP_(Noah|Lune)'; $back = & $n '"ev":"tr_revive"'
                    Write-Host "   $(if ($lowN -and $deaths -and $back) { 'OK ' } else { 'BAD' }) low health on $lowN enemy turns, $deaths hero deaths, $back revives, $(& $n '"ev":"tr_raise"') of them by the test"
                    if (-not $isHost) { Write-Host "   $(if ((& $n '"ev":"coop_repair_parts".*"failed":0') -and -not (& $n '"ev":"coop_repair_parts".*"failed":[1-9]')) { 'OK ' } else { 'BAD' }) weak point switched off on this side only, put back by the mod" }
                }
                $seen = @{}
                Select-String -Path $log.FullName -Pattern '"ev":"tr_turn"' | ForEach-Object {
                    $e = $_.Line | ConvertFrom-Json
                    foreach ($p in $e.data.state.players) { if (-not $p.dead) { if (-not $seen[$p.name]) { $seen[$p.name] = @() }; $seen[$p.name] += @{ turn = $e.turn; n = [int]$p.pictos } } }
                }
                foreach ($h in $seen.Keys) {
                    $first = $seen[$h][0]; $last = $seen[$h][-1]
                    Write-Host "   $(if ($last.n -ge $(if ($Weak) { 5 } else { 40 })) { 'OK ' } else { 'BAD' }) ${h}: $($first.n) pictos active on turn $($first.turn), $($last.n) on turn $($last.turn)"
                }
            }
            Select-String -Path $log.FullName -Pattern '"ev":"coop_resync",' | ForEach-Object { $e = $_.Line | ConvertFrom-Json; Write-Host "   $(if ($e.data.fixed) { 'fixed    ' } else { 'NOT FIXED' }) turn $($e.turn): $((@($e.data.diff) | ForEach-Object { "$($_.u.Split(':')[0]) $($_.f)" }) -join ', ')" }
        }
    }
    if ($Defeat -and (Test-Path $res)) { (Get-Content $res -Raw | ConvertFrom-Json).checks | Where-Object { -not $_.ok } | ForEach-Object { Write-Host "   check $($_.name): expected $($_.expected), got $($_.actual)" } }
}

# Hits per enemy turn, stage by stage.
$count = @{}
foreach ($stage in $Stages.Split(",")) {
    $log = Get-ChildItem (Join-Path $batch $stage) -Filter "e33coop-*.jsonl" -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $log) { continue }
    foreach ($m in (Select-String -Path $log.FullName -Pattern '"ev":"coop_enemy_hit","turn":(\d+)')) {
        $t = [int]$m.Matches[0].Groups[1].Value
        if (-not $count[$t]) { $count[$t] = @{} }
        $count[$t][$stage] = 1 + [int]$count[$t][$stage]
    }
}
$count.Keys | Where-Object { $_ -le $MaxTurns } | Sort-Object | ForEach-Object {
    $row = [ordered]@{ Turn = $_ }
    foreach ($stage in $Stages.Split(",")) { $row[$stage] = [int]$count[$_][$stage] }
    [pscustomobject]$row
} | Format-Table -AutoSize | Out-String -Width 100 | Write-Host
$zip = "$batch.zip"
Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force
Write-Host "Done: $zip"
