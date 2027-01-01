# Plates and hero armor (pictos with Defense), see docs/DECISIONS.md D46 and D51. Three fights, against the enemies of Spring Meadows (-Against meadows) or Eveque (-Against eveque).
# meadows: host and client fight the Chromatic Lancelier (3 plates, bar at the top) with its helpers, one of them a Portier (2 plates, at its own small bar), and
#          the fight by hand is Gustave and Lune at level 3 against a Portier, a Lancelier and a Volester. What follows is about eveque, all four heroes:
#   host     by itself: the game hosts, fakepeer.exe plays Lune and Sciel and records what the host sends. Eveque has 10 plates, so that Overcharge
#            and Breaks show and skills like Immolation, Rockslide and Shatter can be seen to take none, and Gustave is far too strong, so that the limit per attack does.
#   client   by itself: the game joins that recorded fight and plays Lune and Sciel. Both sides must count the same plates and the same damage.
#   play     by hand: all four heroes, one player, level 4, their starting skills, two pictos each, Eveque with the normal 3 plates. Ends when the fight is won or lost.
# story (-Against story): one short fight by itself, Gustave and Lune against Eveque as the story has it while the game's tutorials are on, which is another entry in the game's files.
# All three also show the plates as pictures behind the boss's health bar and the card that explains them (-e33platesui=1, D51). The first two close the card by themselves.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [string]$Stages = "host,client,play",
    [ValidateSet("meadows", "eveque", "story")][string]$Against = "meadows",
    [int]$Seed = 1234,
    [int]$MaxTurns = 45,
    [int]$SettleSec = 8,
    [int]$PlaySec = 3000,
    [switch]$NoWait,           # don't wait for Enter before the fight by hand (simulate-armor-test.ps1)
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
$keep = "$dll.before-armor-test"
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

$party = @("Frey", "Lune", "Maelle", "Sciel")
$meadows = $Against -eq "meadows"
$story = $Against -eq "story"
if ($story) { $Stages = "play"; $NoWait = $true; $PlaySec = 480 }   # by itself: a few turns are enough to see the plates, the card and the blocked hits
# The plates that each enemy has to have.
function Get-Plates($stage) {
    if ($story) { return @{ SM_Boss_Eveque_ShieldTutorial = 3 } }
    if (-not $meadows) { return @{ SM_Boss_Eveque = $(if ($stage -eq "play") { 3 } else { 10 }) } }
    if ($stage -eq "play") { @{ SM_Portier = 2 } } else { @{ SM_Lancelier_Alpha = 3; SM_Portier = 2 } }
}
$pictos = @{ Frey = @("rewardingmark", "healingparry"); Lune = @("healingmark", "sosshell"); Maelle = @("teamwork", "burningmark"); Sciel = @("cleansingtint", "weakeningmark") }
function New-Scenario($stage) {
    $play = $stage -eq "play"
    $sc = [ordered]@{
        name = "armor_$stage"; save = "e33coop-test/REPEAT"; add_heroes = @("Maelle", "Sciel"); party = $party; encounter = "SM_Eveque*1"; enemy_level = 4
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}
    }
    if ($meadows) { $sc.encounter = $(if ($play) { "SM_Portier*1Lancelier*1Volester*1" } else { "SM_Lancelier_Alpha" }) }
    if ($story) { $sc.encounter = "SM_Eveque_ShieldTutorial*1" }
    if (($meadows -or $story) -and $play) { $sc.add_heroes = @(); $sc.party = @("Frey", "Lune"); $sc.enemy_level = 3 }
    foreach ($h in $sc.party) { $big = $h -eq "Frey" -and -not $play; $sc.builds[$h] = @{ level = $(if ($big) { 40 } elseif ($meadows -and $play) { 3 } else { 4 }); weapon = $(if ($big) { 25 } else { 2 }); attributes = "mixed"; pictos = $pictos[$h]; picto_level = 1 } }
    if ($story) {
        $sc.close_pause = $true; $sc.action_delay_s = 1.5; $sc.combo_auto_success = 0; $sc.timeout_s = $PlaySec - 60; $sc.max_turns = 12; $sc.hero_ap = 9; $sc.full_charge = @(2, 3)   # first his combo, which also takes the shields away, then full Overcharges: one plate each
        $sc.immortal_heroes = $true; $sc.hero_hp = 99999; $sc.defense = @("parry")
        $sc.actions = @((Skill "Frey" "Combo1_Gustave"), (Skill "Frey" "UnleashCharge"), (Skill "Frey" "UnleashCharge"), (Skill "Lune" "IceGust"))
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1", "-e33platescard=6")
        return $sc
    }
    if ($play) {
        $sc.manual = $true; $sc.defense = @("manual"); $sc.max_turns = 1000; $sc.timeout_s = $PlaySec - 60
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1")
        return $sc
    }
    $sc.learn = @((Asset "Frey" "PerfectBreak"), (Asset "Lune" "EarthSpike"), (Asset "Maelle" "FleuretFury")); $sc.prep = @{ Maelle = @(@{ "break" = 0 }, @{ stance = 3; parries = 10; statuses = @(, @{ unit = "E0"; buff = "Marked"; source = "H0"; stacks = 1; turns = 3 }) }, @{}, @{ "break" = 0 }, @{}, @{}, @{ "break" = 0 }) }   # second turn: Percee can cash in its parries, in the fifth it can't. First, fourth and seventh turn (the fight can be over after four: Percee's hit has no limit): Eveque's yellow bar is full, and Fleuret Fury, which takes no plate by itself, breaks it
    $sc.target_hero = "Maelle"; $sc.full_charge = @(3)   # for Gustave's second Overcharge
    $sc.close_pause = $true; $sc.action_delay_s = 1.5; $sc.combo_auto_success = 0; $sc.timeout_s = 840; $sc.hero_ap = 9
    $sc.immortal_heroes = $true; $sc.hero_hp = 99999; $sc.heal_enemies = $true; $sc.enemy_hp_x = 1; $sc.break_after = 99
    $sc.defense_turns = $defPlan; $sc.actions = $acts
    $sc.max_turns = $MaxTurns + $(if ($stage -eq "host") { 3 } else { 0 })   # the host goes further, so that the recording never ends first
    if ($stage -eq "host") { $sc.wait_players = 1; $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off", "-e33platesui=1", "-e33platescard=6"); if (-not $meadows) { $sc.launch_args += "-e33rules=plates=SM_Boss_Eveque=10" } }
    else { $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off", "-e33platesui=1", "-e33platescard=6") }
    $sc
}
$defPlan = @(@("parry"), @("parry"), @("fail"), @("dodge", "fail"))   # Maelle is the target on every second enemy turn: they parry everything on half of those
$first = Skill "Frey" "Combo1_Gustave"; if ($meadows) { $first.target = "enemy:1" }   # the Portier among the helpers: its own bar shows when it is hit
$acts = @($first, (Skill "Frey" "UnleashCharge"), (Skill "Frey" "UnleashCharge"), (Skill "Frey" "PerfectBreak_Gustave"), (Skill "Lune" "IceGust"), (Skill "Lune" "Immolation"), (Skill "Lune" "RockSlide"),
          (Skill "Maelle" "FleuretFury"), (Skill "Maelle" "Percee"), (Skill "Maelle" "Spark"), (Skill "Sciel" "Foretelling2"), (Skill "Sciel" "GrimPrediction"))

# What the logs say about plates and armor.
function Show-Armor($ev, $stage) {
    foreach ($h in @(& $ev '"ev":"armor_hero"')) { Say ($h.data.armor -gt 0 -and $h.data.read -and $h.data.pictos -notlike "*not found*") "armor of $($h.data.hero -replace '^Frey$', 'Gustave'): $($h.data.armor), Defense $($h.data.defense) ($($h.data.pictos))" }
    $first = @(& $ev '"ev":"armor_plates"'); $want = Get-Plates $stage
    Say (-not @($want.Keys | Where-Object { $k = $_; -not @($first | Where-Object { $_.data.enemy -eq $k -and $_.data.plates -eq $want[$k] }).Count }).Count -and -not @($first | Where-Object { $want[$_.data.enemy] -ne $_.data.plates }).Count) "enemies with plates: $(@($first | ForEach-Object { "$($_.data.enemy) $($_.data.plates)" }) -join ', ')"
    $hits = @(& $ev '"ev":"armor_hit"'); $onEnemy = @($hits | Where-Object { $_.data.enemy }); $onHero = @($hits | Where-Object { -not $_.data.enemy -and $_.data.armored })
    Say ($onEnemy.Count) "hits on plates: $($onEnemy.Count), let through $(@($onEnemy | ForEach-Object { [math]::Round(100 * $_.data.times, 1) } | Sort-Object -Unique) -join '%, ')%"
    $cut = @(& $ev '"ev":"armor_reduce"'); $hard = @($cut | Where-Object { $_.data.taken -lt $_.data.asked })
    Say ($cut.Count) "health taken from an enemy with plates went through the mod $($cut.Count) times, held back $($hard.Count) times"
    $over = @($onEnemy | Where-Object { $_.data.allowed -ge 0 -and $_.data.lost -gt $_.data.allowed + 1 })
    Say (-not $over -and ($hard.Count -or $stage -eq "play")) "limit per attack: $($over.Count) hits over it, largest loss in one hit $(@($onEnemy | ForEach-Object { [math]::Round($_.data.lost) } | Measure-Object -Maximum).Maximum)"
    $miss = @(& $ev '"ev":"armor_(limit_missed|error)"'); Say (-not $miss) "problems reported by the mod: $($miss.Count)$(if ($miss) { ' (' + ($miss[0].data | ConvertTo-Json -Compress) + ')' })"
    $broken = @(& $ev '"ev":"armor_plate_broken"')
    Say ($broken.Count -or ($stage -eq "play" -and -not $story)) "plates broken: $($broken.Count) ($(@($broken | ForEach-Object { "turn $($_.turn) $($_.data.why -replace '^(counter:.*|[A-Za-z]+).*$', '$1') -$($_.data.plates)" }) -join ', '))"
    if ($stage -ne "play") {
        $want = [ordered]@{ "UnleashCharge 1" = "Overcharge, full"; "break 1" = "a Break" }
        foreach ($k in $want.Keys) { Say (@($broken | Where-Object { "$($_.data.why) $($_.data.plates)" -eq $k }).Count) "   seen: $($want[$k]), $($k.Split(' ')[1]) off" }
    }
    $weak = @($broken | Where-Object { $_.data.why -eq "UnleashCharge" -and -not $_.data.full_charge }); Say (-not $weak) "plates taken by Overcharge without full charges: $($weak.Count)"
    $other = @($broken | Where-Object { $_.data.why -notin "UnleashCharge", "break" })
    Say (-not $other) "plates taken by anything but a Break or Overcharge: $($other.Count)$(if ($other) { ' (' + (@($other | ForEach-Object { $_.data.why } | Sort-Object -Unique) -join ', ') + ')' })"
    Write-Host "   Breaks (yellow bar full, then a skill that can Break): $(@(& $ev '"ev":"armor_break"').Count)"
    $open = @($onEnemy | Where-Object { $_.data.broken }); $phys = @($open | Where-Object { $_.data.element -eq 1 })
    Say ($stage -eq "play" -or ($open.Count -and -not @($open | Where-Object { [math]::Abs($_.data.times - $(if ($_.data.element -eq 1) { 1.2 } else { 1 })) -gt 0.001 }).Count)) "hits while it was broken, plates ignored: $($open.Count), $($phys.Count) of them physical with 20% more; recovered $(@(& $ev '"ev":"armor_recovered"').Count) times"
    # Does the game itself raise damage on a broken enemy? Same hero, skill and element, no critical hits: what is left after the mod's own changes.
    $part = { param($h) [double]$h.data.dealt / ([double]$h.data.attack * $h.data.power_mult * $h.data.mult * $h.data.times) }
    $clean = @($onEnemy | Where-Object { $_.data.landed -and -not $_.data.critical -and $_.data.skill -and $_.data.attack -gt 0 -and $_.data.mult -gt 0 -and $_.data.dealt -gt 0 -and -not $_.data.cut })
    foreach ($g in @($clean | Group-Object { "$($_.data.by) $($_.data.skill) $($_.data.element)" })) {
        $x = @($g.Group | Where-Object { $_.data.broken }); $y = @($g.Group | Where-Object { -not $_.data.broken })
        if ($x -and $y) { Write-Host "   $($g.Name): the game's own damage is $([math]::Round(($x | ForEach-Object { & $part $_ } | Measure-Object -Average).Average / ($y | ForEach-Object { & $part $_ } | Measure-Object -Average).Average, 2)) times as much on the broken enemy ($($x.Count) hits against $($y.Count))" }
    }
    $bar = @($onEnemy | Where-Object { $_.data.landed -and $_.data.lost -gt 0 -and $_.data.break_bar -gt $_.data.bar_before })
    if ($bar) { Write-Host "   yellow bar filled per point of health lost: $([math]::Round(($bar | ForEach-Object { $_.data.break_bar - $_.data.bar_before } | Measure-Object -Sum).Sum / ($bar | ForEach-Object { $_.data.lost } | Measure-Object -Sum).Sum, 2)), full at $(@($bar | ForEach-Object { $_.data.break_max } | Sort-Object -Unique) -join ', ')" }
    $through = @($onEnemy | Where-Object { $_.data.pierced }); Say ($through.Count -or $stage -eq "play") "hits of Percee past the plates and the limit, with its 10 parries: $($through.Count); without them, blocked like any hit: $(@($onEnemy | Where-Object { $_.data.skill -eq "Percee" -and -not $_.data.pierced }).Count)"
    $land = @($onHero | Where-Object { $_.data.landed }); $bad = @($land | Where-Object { -not $_.data.ok })
    Say (($land.Count -or $stage -eq "play") -and -not $bad) "physical hits on heroes: $($land.Count) landed, $($bad.Count) of another kind than expected$(if ($land) { ", with armor and without Defense they do $([math]::Round(100 * ($land | ForEach-Object { $_.data.times } | Measure-Object -Average).Average))% of the game's damage" })"
}

# The pictures of the plates, and the card.
function Show-Pictures($ev, $stage) {
    $made = @(& $ev '"ev":"plates_ui"'); $wrong = @($made | Where-Object { $_.data.pictures -ne $_.data.wanted }); $want = Get-Plates $stage
    Say (-not @($want.Values | Where-Object { $n = $_; -not @($made | Where-Object { $_.data.start -eq $n }).Count }).Count -and -not $wrong) "plates drawn $($made.Count) times, $($wrong.Count) times with a picture missing"
    if ($want.ContainsKey("SM_Portier")) {
        $place = @(& $ev '"ev":"plates_place"')
        Say (@($place | Where-Object { $_.data.how -like "*the bar" }).Count) "the Portier's plates are $(if ($place) { $place[0].data.how } else { 'nowhere, its health bar never showed' }) ($($place[0].data.widget) $($place[0].data.bar))"
    }
    $fail = @(& $ev '"ev":"plates_picture_error"'); if ($fail) { Write-Host "      $($fail[0].data | ConvertTo-Json -Compress)" }
    $fell = @($made | Where-Object { $_.data.falling -gt 0 }); $open = @($made | Where-Object { $_.data.broken })
    Say ($(if ($story) { $fell.Count } else { ($fell.Count -and $open.Count) -or $stage -eq "play" })) "seen falling off: $($fell.Count) times, hanging loose during a Break: $($open.Count) times"
    $card = @(& $ev '"ev":"plates_card"'); $shown = @($card | Where-Object { $_.data.open }); $closed = @($card | Where-Object { -not $_.data.open })
    Say ($shown.Count -eq 1 -and $closed.Count -eq 1) "card about plates: shown $($shown.Count) times, closed by $(@($closed | ForEach-Object { "$($_.data.why) after $([math]::Round($_.data.after_s)) s" }) -join ', ')"
    Say (@(& $ev '"ev":"coop_pause_local"' | Where-Object { $_.data.paused -and $_.data.in_battle }).Count) "the fight waited while the card was open"
}

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-armor")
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
        Save-Json $scenario (New-Scenario $stage)
        $limit = $(if ($stage -eq "play") { $PlaySec } else { 900 })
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
        if ($story) { Write-Host "One short fight by itself against the story's Eveque, hands off. About 3 minutes." }
        elseif ($stage -eq "play") {
            try { [console]::Beep(880, 400); [console]::Beep(1175, 600) } catch { }
            Write-Host ""
            Write-Host "YOUR TURN: the game opens now. You play $(if ($meadows) { "Gustave and Lune against a Portier, a Lancelier and a Volester" } else { "all four heroes against Eveque" }). Play until you win or lose, the game then closes by itself." -ForegroundColor Green
            if (-not $NoWait) { Read-Host "Press Enter when you are back at the PC" | Out-Null }
        } else { Write-Host "Fight '$stage': by itself, hands off." }
        $size = $(if ($stage -eq "play" -and -not $story) { @() } else { @("-windowed", "-ResX=1280", "-ResY=720") })
        & $SteamExe -applaunch 1903340 @size "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; break }
        if ($stage -eq "host") { Start-Process $fakePeer -ArgumentList $peerArgs -WindowStyle Hidden }
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            if (((Get-Date) - $shot).TotalSeconds -ge $(if ($stage -eq "play" -and -not $story) { 10 } else { 5 })) { Save-Picture $dir; $shot = Get-Date }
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
        foreach ($a in @(& $ev '"ev":"tr_arena"')) { Write-Host "   arena: $(if ($a.data.own) { "the boss's own ($($a.data.own))" } else { 'the one closest to the save, not the real place of this fight' })" }
        foreach ($c in @(& $ev '"ev":"fight_camera_sum"')) { Write-Host "   enemy attack cameras: $($c.data.shots), $($c.data.blocked) with scenery in the way" }
        Show-Armor $ev $stage
        Show-Pictures $ev $stage
        if ($stage -eq "play") { continue }
        $fight[$stage] = @{}
        foreach ($t in @(& $ev '"ev":"tr_turn"')) { $fight[$stage][[int]$t.turn] = "$($t.data.actor) " }
        foreach ($e in @(& $ev '"ev":"armor_(hit|plate_broken)"')) {
            $x = $e.data; $k = [int]$e.turn
            if ($e.ev -eq "armor_hit") { if ($x.landed) { $fight[$stage][$k] += "[$($x.on) lost $([math]::Round($x.lost)) at $([math]::Round($x.times, 3))] " } }
            else { $fight[$stage][$k] += "[plate, $($x.left) left] " }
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
}
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
if (-not $env:CI) { 1..3 | ForEach-Object { try { [console]::Beep(1000, 500) } catch { }; Start-Sleep -Milliseconds 200 } }   # the test is over (Dan, 2027-01-01)
