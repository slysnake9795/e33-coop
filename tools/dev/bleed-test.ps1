# Sciel in Twilight: bleed stacks, Harvest and End Slice, half of the plates, and the card from Overcharge, see docs/DECISIONS.md D56. Spring Meadows at level 4 against a Portier (2 plates), a Lancelier and a Volester.
#   first    by itself, a handful of turns, one launch: only Sciel against a Portier, in Twilight from the start, Twilight Slash every turn. Does bleed land, show at the health bar and tick? The other three only after this one:
#   card     by itself, one launch: Gustave and Sciel against a Portier. Twilight ends with Harvest, then Overcharge breaks the Portier before Sciel's next skill: the card must wait for that
#            skill, which still gives its own card, and then Twilight must come again.
#   host     by itself, against one Portier: the game hosts, fakepeer.exe plays Lune and Sciel and records what the host sends. Gustave breaks the Portier with Overcharge, which gives Sciel a card.
#            Sciel's turns: Twilight Slash without Twilight; with cards from the test, Twilight Slash leaves stacks; End Slice rips them open. Gustave breaks the Portier again, right after
#            Twilight: that card has to wait for Sciel's next skill. Then a Sun card from the test brings a second Twilight and new stacks. (Harvest: proven in build 184.)
#   client   by itself: the game joins that recorded fight and plays Lune and Sciel. Both sides must have the same bleed at every moment.
#   play     by hand: all four heroes against the Eveque, one player; Sciel has Harvest and End Slice, too, and gets a Sun and a Moon card on the second turn. Ends when the fight is won or lost.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [string]$Stages = "first",
    [int]$Seed = 1234,
    [int]$MaxTurns = 29,
    [int]$SettleSec = 8,
    [int]$PlaySec = 3000,
    [switch]$NoWait,           # don't wait for Enter before the fight by hand (simulate-bleed-test.ps1)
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
$keep = "$dll.before-bleed-test"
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
$pictos = @{ Frey = @("rewardingmark", "healingparry"); Lune = @("healingmark", "sosshell"); Maelle = @("teamwork", "burningmark"); Sciel = @("cleansingtint", "weakeningmark") }
function New-Scenario($stage) {
    $sc = [ordered]@{
        name = "bleed_$stage"; save = "e33coop-test/REPEAT"; add_heroes = @("Maelle", "Sciel"); party = $party; encounter = "SM_Portier*1Lancelier*1Volester*1"; enemy_level = 4
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}
    }
    if ($stage -eq "first") { $sc.party = @("Sciel"); $sc.encounter = "SM_Portier*1" }
    if ($stage -eq "card") { $sc.party = @("Frey", "Sciel"); $sc.encounter = "SM_Portier*1" }
    foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = $pictos[$h]; picto_level = 1 } }
    $sc.learn = @((Asset "Frey" "PerfectBreak"), (Asset "Sciel" "Harvest"), (Asset "Sciel" "EndSlice"))
    if ($stage -eq "play") {
        $sc.manual = $true; $sc.defense = @("manual"); $sc.max_turns = 1000; $sc.timeout_s = $PlaySec - 60
        # The boss has the health for several of Sciel's turns: against the Portier, Lancelier and Volester there were only three, all without a Moon card, so no bleed at all (build 194).
        $sc.encounter = "SM_Eveque*1"; $sc.prep = @{ Sciel = @(@{}, @{ cards = @("Sun", "Moon") }) }
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1")
        return $sc
    }
    $sc.close_pause = $true; $sc.action_delay_s = 1.5; $sc.combo_auto_success = 0; $sc.timeout_s = 1140; $sc.hero_ap = 9
    $sc.immortal_heroes = $true; $sc.hero_hp = 99999; $sc.heal_enemies = $true; $sc.enemy_hp_x = 1; $sc.break_after = 99
    $sc.target_hero = "Frey"; $sc.defense_turns = $defPlan
    # Cards given at the start of one of Sciel's turns bring Twilight at once, for that turn and the next one. Not on the first turn: when Sciel's first skill of a fight is in Twilight, that ends after it.
    $four = @("Sun", "Sun", "Moon", "Moon")
    if ($stage -eq "first") {
        $sc.target_hero = "Sciel"; $sc.heal_enemies = $false; $sc.enemy_hp_x = 5; $sc.action_delay_s = 3; $sc.done = @{ Sciel = 4 }; $sc.max_turns = 14
        $sc.actions = @(1..4 | ForEach-Object { Skill "Sciel" "GrimPrediction" })
        $sc.prep = @{ Sciel = @(, @{ cards = $four }) }
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3")
        return $sc
    }
    if ($stage -eq "card") {
        # Gustave breaks it on every turn of his (without Charges that costs no plate), so that one of them falls between Twilight's end and Sciel's next skill, whoever is faster.
        $sc.target_hero = "Sciel"; $sc.enemy_hp_x = 5; $sc.done = @{ Sciel = 6 }; $sc.max_turns = 24
        $sc.actions = @(1..8 | ForEach-Object { Skill "Frey" "UnleashCharge" }) + @("GrimPrediction", "GrimPrediction", "Harvest", "GrimPrediction", "GrimPrediction", "GrimPrediction" | ForEach-Object { Skill "Sciel" $_ })
        $sc.prep = @{ Frey = @(1..8 | ForEach-Object { @{ break = 0 } }); Sciel = @(@{}, @{ cards = $four }, @{}, @{}, @{ cards = @("Sun") }, @{}) }
        $sc.launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=3")
        return $sc
    }
    $sc.encounter = "SM_Portier*1"; $sc.actions = $acts; $sc.done = @{ Sciel = 5 }; $sc.done_extra = $(if ($stage -eq "host") { 3 } else { 0 })
    $sc.prep = @{ Frey = @(@{ break = 0 }, @{}, @{}, @{ break = 0 }); Sciel = @(@{}, @{ cards = $four }, @{}, @{}, @{ cards = @("Sun") }) }
    $sc.max_turns = $MaxTurns + $(if ($stage -eq "host") { 3 } else { 0 })   # the host goes further, so that the recording never ends first
    if ($stage -eq "host") { $sc.wait_players = 1; $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off", "-e33rules=extra=off", "-e33platescard=6") }
    else { $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33updates=off", "-e33platescard=6") }
    $sc
}
$defPlan = @(@("fail"), @("parry"), @("fail", "dodge"))
$acts = @((Skill "Frey" "UnleashCharge"), (Skill "Frey" "Combo1_Gustave"), (Skill "Frey" "Combo1_Gustave"), (Skill "Frey" "UnleashCharge"), (Skill "Frey" "Combo1_Gustave"), (Skill "Lune" "Immolation"), (Skill "Maelle" "Percee")) +
        @("GrimPrediction", "GrimPrediction", "EndSlice", "GrimPrediction", "GrimPrediction" | ForEach-Object { Skill "Sciel" $_ })

# What the log says about bleed.
function Show-Bleed($ev, $stage) {
    $auto = $stage -ne "play"; $all = $stage -in "host", "client"   # all: everything must have happened
    $rules = @(& $ev '"ev":"balance_rules"'); Say ($rules.Count -and -not $rules[0].data.unreadable -and "$($rules[0].data.rules)" -match "bleed on") "bleed rules: $([regex]::Match("$($rules[0].data.rules)", 'bleed o.*?twilight_plates \S+?(?=;|$)').Value)"
    $tw = @(& $ev '"ev":"hs_twilight"'); $in = @($tw | Where-Object { $_.data.on })
    Say ($in.Count -or -not $auto) "Twilight: $(@($tw | ForEach-Object { "turn $($_.turn) $(if ($_.data.on) { "on, $($_.data.cards) cards" } else { 'off' })" }) -join ', ')"
    $hit = @(& $ev '"ev":"bleed_hit"')
    Say ($hit.Count -or -not $auto) "hits that left bleed: $($hit.Count)"
    if (-not $auto -and -not $hit.Count) { Write-Host "   NOT SEEN: there was no bleed in this fight, so the lines about bleed below say nothing" -ForegroundColor Yellow }
    foreach ($h in $hit) { Write-Host "      turn $($h.turn) $($h.data.skill) on $($h.data.enemy): $($h.data.cards) cards, took $([math]::Round($h.data.all)), $($h.data.new_stacks) new stacks of $($h.data.each) a turn, now $($h.data.stacks) with $([math]::Round($h.data.left)) left" }
    $seen = @(& $ev '"ev":"bleed_ui"'); Say ($seen.Count -or -not $auto) "stacks shown at a health bar: $($seen.Count) times ($(@($seen | Select-Object -First 6 | ForEach-Object { $_.data.text }) -join ', '))"
    foreach ($k in @(@("bleed_tick", "bleed at the end of the enemy's turn"), @("bleed_burst", "End Slice ripped it open"))) {
        $x = @(& $ev "`"ev`":`"$($k[0])`""); $wrong = @($x | Where-Object { -not $_.data.ok })
        Say (($x.Count -or -not $auto -or ($k[0] -eq "bleed_burst" -and -not $all)) -and -not $wrong) "$($k[1]): $($x.Count) times, $($wrong.Count) times not the wanted damage ($(@($x | Select-Object -First 8 | ForEach-Object { "turn $($_.turn) $([math]::Round($_.data.lost))/$($_.data.wanted)" }) -join ', '))"
        if ($x.Count) { Write-Host "      $($x[0].data.info)" }
    }
    $odd = @(& $ev '"ev":"bleed_(error|changed)"'); Say (-not $odd) "bleed damage that the game changed, or parts not found: $($odd.Count)"
    $har = @(& $ev '"ev":"bleed_harvest"'); $heal = @(& $ev '"ev":"bleed_heal"'); $up = @(& $ev '"ev":"bleed_raise"'); $rose = @(& $ev '"ev":"hs_mayhem_raised"')
    Say (-not @($heal | Where-Object { -not $_.data.ok }).Count) "Harvest used up bleed: $(@($har | ForEach-Object { "turn $($_.turn) $($_.data.stacks) stacks, healed $([math]::Round(100 * $_.data.heal))%, $($_.data.raised) of $($_.data.fallen) fallen raised" }) -join ', ')"
    Say (-not @($rose | Where-Object { -not $_.data.ok }).Count -and $rose.Count -ge $up.Count) "raised by Harvest: $($up.Count), standing a turn later: $(@($rose | Where-Object { $_.data.ok }).Count)"
    $own = @(& $ev '"ev":"armor_hit"' | Where-Object { $_.data.enemy -and $_.data.plates -gt 0 -and -not $_.data.broken -and -not $_.data.pierced }); $half = @($own | Where-Object { $_.data.half })
    # 9.5% for each plate, half of that for Sciel.
    $wrong = @($own | Where-Object { $_.data.mult -gt 0 -and [math]::Abs($_.data.times - (1 - 0.095 * $_.data.plates * $(if ($_.data.half) { 0.5 } else { 1 }))) -gt 0.001 })
    Say (($half.Count -or -not $auto) -and -not $wrong -and -not @($half | Where-Object { $_.data.by -ne "Sciel" }).Count) "hits on plates: $($own.Count), $($half.Count) of them Sciel's in Twilight with half of the plates, $($wrong.Count) with a wrong share"
    $gift = @(& $ev '"ev":"hs_break_gift"' | Where-Object { $_.data.hero -eq "Sciel" }); $none = @(& $ev '"ev":"hs_break_no_card"')
    $wrong = @($gift | Where-Object { -not $_.data.ok -or $_.data.want -ne $(if ($_.data.moon -gt $_.data.sun) { "Moon" } else { "Sun" }) })
    Say ((($gift.Count + $none.Count) -or -not $all) -and -not $wrong) "card from Overcharge: $(@($gift | ForEach-Object { "had $($_.data.sun) Sun $($_.data.moon) Moon, got $($_.data.want)" }) -join ', '), none because of Twilight: $($none.Count)"
    $owed = @(& $ev '"ev":"hs_card_owed"'); $later = @($gift | Where-Object { $owed.Count -and $_.turn -gt $owed[0].turn })
    Say (-not $owed.Count -or $later.Count) "card that waited for Sciel's next skill after Twilight: kept back on turn $(@($owed | ForEach-Object { $_.turn }) -join ', '), given on turn $(@($later | ForEach-Object { $_.turn }) -join ', ')"
    Say ($in.Count -ge 2 -or -not $all) "Twilight came back after that: $($in.Count) times in all"
}

# The card that waits: each turn in a line, then the answers.
function Show-Card($ev) {
    $all = @(& $ev '"ev":"(tr_turn|hs_twilight|hs_card_owed|hs_break_no_card|hs_break_gift|hs_omen|bleed_[a-z_]+)"')
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "hs_twilight" { "   Twilight $(if ($d.on) { "with $($d.cards) cards" } else { 'over' })" }
            "hs_omen" { "   $($d.skill): Sun $(if ($d.sun_given) { 'given' } else { 'no' }), Moon $(if ($d.moon_given) { 'given' } else { 'no' })" }
            "hs_break_no_card" { "   Overcharge: no card, Twilight" }
            "hs_card_owed" { "   Overcharge: the card waits" }
            "hs_break_gift" { if ($d.hero -eq "Sciel") { "   Sciel got a $($d.want): $($d.sun_after) Sun, $($d.moon_after) Moon" } }
            "bleed_hit" { "   $($d.new_stacks) new stacks" }
            "bleed_tick" { "   bleed: $($d.wanted)" }   # not what was lost: this test holds the enemy above its real maximum, and the game puts it back there
        }
        if ($line) { Write-Host "      $line" }
    }
    $owed = @($all | Where-Object { $_.ev -eq "hs_card_owed" })
    Say ($owed.Count) "a card had to wait: $($owed.Count) times"
    if (-not $owed.Count) { return }
    $t = $owed[0].turn
    $skill = @($all | Where-Object { $_.ev -eq "hs_omen" -and $_.turn -gt $t })
    Say ($skill.Count -and ($skill[0].data.sun_given -or $skill[0].data.moon_given)) "Sciel's next skill gave its own card"
    Say (@($all | Where-Object { $_.ev -eq "hs_break_gift" -and $_.data.hero -eq "Sciel" -and $_.data.ok -and $skill.Count -and $_.turn -eq $skill[0].turn }).Count) "the waiting card came after that skill"
    Say (@($all | Where-Object { $_.ev -eq "hs_twilight" -and $_.data.on -and $_.turn -gt $t }).Count) "Twilight came again"
    $odd = @($all | Where-Object { $_.ev -in "fixed_hit_error", "fixed_hit_changed" }); Say (-not $odd) "bleed with a wrong number: $($odd.Count)"
}

# The short first fight: each turn in a line, then the answers.
function Show-First($ev) {
    $all = @(& $ev '"ev":"(tr_turn|hs_twilight|bleed_[a-z_]+)"')
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "hs_twilight" { "   Twilight $(if ($d.on) { "with $($d.cards) cards" } else { 'over' })" }
            "bleed_hit" { "   $($d.skill) took $([math]::Round($d.lost)) health: $($d.new_stacks) stacks of $($d.each) a turn, now $($d.stacks) with $([math]::Round($d.left)) left" }
            "fixed_hit_changed" { "   the game would have shown $($d.game) instead of $($d.wanted)" }
            "bleed_ui" { "   shown at the health bar: $($d.text)" }
            "bleed_tick" { "   bleed took $([math]::Round($d.lost)) of $($d.wanted) wanted, $($d.stacks) stacks go on" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $hit = @($all | Where-Object { $_.ev -eq "bleed_hit" }); $seen = @($all | Where-Object { $_.ev -eq "bleed_ui" }); $tick = @($all | Where-Object { $_.ev -eq "bleed_tick" })
    Say ($hit.Count) "hits that left bleed: $($hit.Count)"
    Say ($seen.Count) "stacks shown at the health bar: $($seen.Count) times"
    Say ($tick.Count -and -not @($tick | Where-Object { -not $_.data.ok }).Count) "bleed took health: $($tick.Count) times, $(@($tick | Where-Object { -not $_.data.ok }).Count) times not the wanted damage"
    if ($tick.Count) { Write-Host "      $($tick[0].data.info)" }
    $odd = @($all | Where-Object { $_.ev -in "fixed_hit_error", "fixed_hit_changed" }); Say (-not $odd) "bleed damage that the game changed, or parts not found: $($odd.Count)"
}

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-bleed")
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
            Write-Host "YOUR TURN: the game opens now. You play all four heroes against the Eveque. On Sciel's second turn Twilight starts by itself: use Twilight Slash there, and End Slice or Harvest on Sciel's next turn. Later you get Twilight again with a Sun card (Focused Foretell) and a Moon card (Twilight Slash). Play until you win or lose, the game then closes by itself." -ForegroundColor Green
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
            if (((Get-Date) - $shot).TotalSeconds -ge $(if ($stage -eq "play") { 10 } elseif ($stage -in "first", "card") { 2 } else { 5 })) { Save-Picture $dir; $shot = Get-Date }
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
        if ($stage -eq "card") { Show-Card $ev; continue }
        Show-Bleed $ev $stage
        if ($stage -eq "play") { continue }
        $fight[$stage] = @{}
        foreach ($t in @(& $ev '"ev":"tr_turn"')) { $fight[$stage][[int]$t.turn] = "$($t.data.actor) " }
        foreach ($e in @(& $ev '"ev":"bleed_(hit|tick|burst|harvest|heal|raise)"')) {
            $x = $e.data
            $fight[$stage][[int]$e.turn] += "[$($e.ev -replace 'bleed_') $($x.spot) $($x.stacks) stacks, lost $([math]::Round([double]$x.lost)), left $([math]::Round([double]$x.left)), raised $($x.raised)] "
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
