# Four heroes in a co-op fight, tested on one PC: heroes 1 and 3 (Gustave, Maelle) for the host, 2 and 4 (Lune, Sciel) for the joining player.
# Maelle and Sciel are added in memory to a COPY of the test save (REPEAT.sav).
#   powershell -ExecutionPolicy Bypass -File four-heroes.ps1 -Build "...\build-42" -Tools "...\tools-42"
# Two launches of the same fight:
#   host:   the game hosts; fakepeer.exe plays Lune and Sciel and records everything the host sends
#   client: the game joins that recorded fight, so it plays Lune and Sciel. Both sides must see the same fight, turn by turn
# Every second enemy turn, an enemy that picks its target at random picks Sciel. Same dodges, parries and misses on both sides.
# -Gauntlet: everything at once, about 48 turns. Full sets of pictos on all four (the joining side starts with none: the mod must give them),
# gun, skills and basic attacks, parries, dodges and hits, statuses on heroes and enemies, low health, deaths, a revive picto, raising the dead.
# On the Portier's turns -Moves says what each player does against its group attack (host:joining player). On the other enemy turns -LowPlan says
# who is hit and with what % of health ("-": nobody, the defense plan of that turn counts). On the joining side only, one weak point and two
# statuses are broken on purpose: the mod must put them right, and those turns are left out of the comparison.
# Then a second, shorter pair of launches (group-host, group-client): one boss that keeps attacking the whole team, for every entry of -Moves.
# -Balance: the plain fight, then the same against one boss (boss-host, boss-client; boss2-... for the second name in -GroupEncounter), to see the stronger enemies for four heroes:
# their HP, speed and attack before and after, and the extra enemy, the same on both sides.
# -HeroSkills: one normal fight for the co-op effects of the starting skills (Lumiere Assault, Overcharge, Immolation, and Ice Lance when it is in $skillActs) and of Healing Light, Earth Rising, Thermal Transfer, Thunderfall and Mayhem, which Lune learns (Electrify runs the same code as Thunderfall and has no place left) for the test: each must come on,
# the same on both sides. Boss launches (-Balance -Stages) are played as usual. Heroes always start a turn with 5 AP, the first three hits of Thunderfall and Electrify always crit. Overcharge was checked before and is left out.
# -AllSkills: every changed skill and picto that hadn't been in the game by build 83, seven launches, only the host's side: Maelle (two), Sciel (two), the nine pictos, Lune's Wildfire, Rockslide and
# Rebirth, and one without F7 with Gustave's six later skills. In the first five each turn of a hero starts with what the skill needs (Get-Plan).
# -Rest: two more launches. One measures the Twilight bonus on Sciel's own basic attack; the other is for what those seven left open: Gustave's five skills after Powerful, Rebirth, Fortune's Fury, Intervention, SOS Shell, Perilous Parry's AP, Swift Stride and the lost parry count.
# -TwoSides: every changed skill of the four heroes and the nine pictos on both sides, eight launches (four fights, each once as host and once joining). The joining side plays Lune and Sciel,
# gets its pictos from the mod, and in the first fight its co-op effects are broken on purpose once: the check at the start of each turn must put them right, and correct nothing else.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Takes a picture of the game window every few seconds. Close the game first; Steam open.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe (CI artifact e33coop-tools)
    [string]$Stages = "host,client",   # with -Gauntlet also group-host,group-client
    [string]$Reuse = "",       # folder of an earlier run whose host launch finished: only the joining side is played
    [string]$Encounter = "SM_Portier*1Lancelier*1Volester*1",
    [switch]$Gauntlet,         # the thorough fight (see above)
    [switch]$Balance,          # the stronger enemies for four heroes (see above)
    [switch]$HeroSkills,       # the co-op effects of the starting skills (see above)
    [switch]$Rest,             # what the first -AllSkills run (build 84) could not show, and the size of the Twilight bonus: two launches, only the host's side
    [switch]$TwoSides,             # the changed skills and pictos on both sides: eight launches (see above)
    [switch]$AllSkills,        # every changed skill and picto that hasn't been in the game yet: seven launches, only the host's side
    [string]$Moves = "parry:parry,parry:fail,fail:parry,dodge:fail,fail:dodge,parry:dodge,dodge:parry,dodge:dodge",   # the next one comes after a group attack
    [string]$GroupEncounter = "MM_MirrorRenoir",
    [int]$GroupTurns = 60,
    [string]$BossHP = "",      # -Balance: "Goblu:5:45,Goblu:12:20" holds that enemy at 45 % of its real health from turn 5, at 20 % from turn 12: for a boss's phases
    [string]$BossDefenses = "", # -Balance: what the heroes do in the boss fights, one plan per enemy turn, one word per hit: "fail dodge parry,parry fail"
    [string]$LowPlan = "-,Sciel:30,Maelle:80,-,Sciel:30,Lune:80,Frey:1,-,Lune:55,Maelle:1,Frey:80,-",
    [int]$PartFlip = 8,        # -Gauntlet: turn from which one weak point is switched off on the joining side
    # -Gauntlet: turn:unit:status:stacks:turns:source (H0 Lune, H1 Maelle, H2 Gustave, H3 Sciel, E0 Portier, E1, E2), on both sides.
    [string]$Statuses = "6:H1:Burn:3:3:E1,6:H3:Powerless:1:3:E1,12:E1:Burn:5:4:H3,12:E2:Defenseless:1:3:H1,16:H0:Defenseless:1:3:E2,16:H1:Powerless:1:3:E0,20:H3:Slow:1:3:E1,20:E0:Marked:1:3:H0,26:E1:Inverted:1:3:H3,26:H2:Marked:1:3:E2,32:H0:Inverted:1:2:E1,32:E2:Powerless:1:3:H2,38:E0:Slow:1:3:H1,38:H3:Burn:3:3:E0",
    [string]$BrokenStatuses = "13:E1:Burn:1:1:H2:edit,17:H0:Defenseless:remove",   # joining side only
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
if ($Rest) { $AllSkills = $true; if (-not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "rest-host,twilight-host" } }
if ($TwoSides) {
    $AllSkills = $true
    if (-not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "skills1-host,skills1-client,skills2-host,skills2-client,rest-host,rest-client,pictos-host,pictos-client" }
    if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 1100 }
}
if ($AllSkills) {
    $HeroSkills = $true
    if (-not $Rest -and -not $TwoSides -and -not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "maelle1-host,maelle2-host,sciel1-host,sciel2-host,pictos-host,new-host,solo-host" }
    if (-not $PSBoundParameters.ContainsKey("Seed")) { $Seed = 39 }
    if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 900 }
    if (-not $PSBoundParameters.ContainsKey("PictureEvery")) { $PictureEvery = 10 }   # about 40 minutes: a smaller zip
}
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
        if ($img.Width -gt 1280) {   # smaller zip
            $small = New-Object System.Drawing.Bitmap($img, 1280, [int](1280 * $img.Height / $img.Width))
            $img.Dispose(); $img = $small
        }
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}
# What the gauntlet has really tested, and what went wrong in it.
function Show-Gauntlet($stage, $ev, $turns, $def) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $name = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    # Pictos: given by the test on the host, by the mod on the joining side.
    if ($stage -eq "host") { foreach ($e in @(& $ev '"ev":"tr_pictos"')) { & $say ($e.data.given -eq $e.data.wanted) "$($e.data.hero): $($e.data.given) of $($e.data.wanted) pictos given $($e.data.failed)" } }
    else {
        $gave = @(& $ev '"ev":"coop_start_pictos"' | Where-Object { $_.data.match -and $_.data.added -gt 0 })
        & $say ($gave.Count -eq 4) "the mod gave all pictos to $($gave.Count) of 4 heroes before the fight, in the host's order ($((@($gave | ForEach-Object { $_.data.added })) -join ', '))"
    }
    foreach ($spot in 0..3) {
        $all = @($turns | ForEach-Object { $t = $_; $t.data.state.players | Where-Object { $_.spot -eq $spot -and -not $_.dead } | ForEach-Object { [int]$_.pictos } })
        & $say ($all.Count -and $all[-1] -ge 30) "$($name[$spot]): $(if ($all) { "$($all[0]) pictos active at the start, $($all[-1]) at the end" } else { 'not seen' })"
    }
    # Actions, per hero.
    $done = @(@(& $ev '"ev":"tr_action"' | ForEach-Object { [pscustomobject]@{ who = "$($_.data.actor)"; type = [int]$_.data.type } }) +
              @(& $ev '"ev":"coop_remote_action"' | ForEach-Object { $e = $_; $a = $turns | Where-Object { $_.turn -eq $e.turn } | Select-Object -First 1; [pscustomobject]@{ who = "$($a.data.actor)"; type = [int]$e.data.action } }))
    foreach ($p in "Noah", "Lune", "Maelle", "Sciel") {
        $m = @($done | Where-Object { $_.who -match $p })
        $sk = @($m | Where-Object { $_.type -eq 5 }).Count
        & $say ($sk -gt 0) "$($p.Replace('Noah', 'Gustave')): $sk skills, $(@($m | Where-Object { $_.type -eq 1 }).Count) basic attacks"
    }
    $lost = @(& $ev '"ev":"(coop_free_aim_shots_lost|coop_free_aim_replay_miss|coop_free_aim_part_differs)"')
    & $say (-not $lost) "gun: $(@(& $ev '"ev":"(tr_free_aim".*"step":"start"|coop_free_aim_start")').Count) turns with shots, $($lost.Count) shots lost or different for the other player"
    foreach ($spot in 0..3) {
        $m = @($def | Where-Object { $_.data.spot -eq $spot })
        $n = @(1, 2, 0 | ForEach-Object { $x = $_; @($m | Where-Object { $_.data.result -eq $x -or ($x -eq 2 -and $_.data.result -eq 3) }).Count })
        Write-Host "   $($name[$spot]): $($n[0]) parries, $($n[1]) dodges, $($n[2]) hits taken"
    }
    # Statuses: every line of the plan, or it never came to it.
    $st = @(& $ev '"ev":"tr_status"')
    $want = @($Statuses.Split(",")).Count + $(if ($stage -eq "host") { 0 } else { @($BrokenStatuses.Split(",")).Count })
    & $say (@($st | Where-Object { $_.data.ok }).Count -eq $want) "statuses set by the test: $(@($st | Where-Object { $_.data.ok }).Count) of $want"
    foreach ($e in $st) { if (-not $e.data.ok) { & $say $false "   turn $($e.turn): $($e.data.do) $($e.data.buff) on $($e.data.unit) $($e.data.err)" } }
    $dead = @(& $ev '"ev":"tr_death".*"who":"BP_(Noah|Lune|Maelle|Sciel)')
    & $say ($dead.Count -ge 2) "hero deaths: $($dead.Count) ($(@($dead | ForEach-Object { "$("$($_.data.who)".Split('_')[1].Replace('Noah', 'Gustave')) turn $($_.turn)" }) -join ', ')), revived by a picto $(@(& $ev '"ev":"tr_revive"').Count - @(& $ev '"ev":"tr_raise"').Count), raised by the test $(@(& $ev '"ev":"tr_raise"').Count)"
    Write-Host "   enemies broken: $(@(& $ev '"ev":"tr_enemy_broken"').Count)"
}
# Attacks on the whole team: what each player did, who took damage, who countered.
function Show-Group($ev, $turns, $def, $group, $grey) {
    $jump = @(& $ev '"ev":"coop_enemy_hit".*"jumpable":true' | ForEach-Object { [int]$_.turn } | Sort-Object -Unique)
    $name = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    $entry = @{}; foreach ($e in @(& $ev '"ev":"tr_moves"')) { $entry[[int]$e.turn] = $Moves.Split(",")[$e.data.entry] }
    $counter = @{}
    foreach ($e in @(& $ev '"ev":"coop_hero_hit"')) { $k = [int]$e.turn; if (-not $counter[$k]) { $counter[$k] = @() }; $counter[$k] += [int]$e.data.hero }
    $seen = @()
    foreach ($t in @($turns | Where-Object { $entry.ContainsKey([int]$_.turn) })) {
        $k = [int]$t.turn
        $m = @($def | Where-Object { $_.turn -eq $k })
        $spots = @($m | ForEach-Object { [int]$_.data.spot } | Sort-Object -Unique)
        if ($spots -notcontains 0 -or $spots -notcontains 3) { continue }
        if ($jump -contains $k) {
            $bad = @($m | Where-Object { ($entry[$k].Split(":")[$(if ($_.data.spot -in 1, 2) { 0 } else { 1 })] -eq "fail") -ne ([int]$_.data.result -eq 0) })
            Write-Host "   $(if ($bad) { 'BAD' } else { 'OK ' }) group attack to jump over, turn ${k}: $(@($m | Where-Object { $_.data.result -eq 4 }).Count) of $($m.Count) jumped"
            continue
        }
        $seen += $entry[$k]
        $last = @($m | Where-Object { $grey -contains "${k}:$($_.data.spot):$($_.data.hit)" }).Count
        $hurt = @($m | Where-Object { $_.data.result -eq 0 } | ForEach-Object { [int]$_.data.spot } | Sort-Object -Unique)
        $hit = @($counter[$k] | Where-Object { $null -ne $_ } | Sort-Object -Unique)
        $wrong = @($m | Where-Object { $grey -notcontains "${k}:$($_.data.spot):$($_.data.hit)" } | Where-Object { $w = $entry[$k].Split(":")[$(if ($_.data.spot -in 1, 2) { 0 } else { 1 })]; $r = [int]$_.data.result; ($w -eq "parry" -and $r -ne 1) -or ($w -eq "dodge" -and $r -lt 2) -or ($w -eq "fail" -and $r -ne 0) })
        Write-Host "   $(if ($wrong) { 'BAD' } else { 'OK ' }) group attack, turn ${k}, $($m.Count) hits$(if ($last) { " ($last of them grey-screen, nobody can stop those here)" }): host $($entry[$k].Split(':')[0]), joining player $($entry[$k].Split(':')[1]); hurt: $(if ($hurt) { ($hurt | ForEach-Object { $name[$_] }) -join ', ' } else { 'nobody' }); countered: $(if ($hit) { ($hit | ForEach-Object { $name[$_] }) -join ', ' } else { 'nobody' })"
    }
    $left = @($Moves.Split(",") | Where-Object { $seen -notcontains $_ })
    Write-Host "   $(if ($group -and $left) { 'BAD' } else { 'OK ' }) combinations (host:joining player) tried here: $(@($seen | Sort-Object -Unique).Count) of $($Moves.Split(',').Count)$(if ($left) { ", not: $($left -join ', ')" })"
}

# Mayhem with four Stains of one kind. $kind: fire, ice, lightning, earth or light, "": all of them in one fight.
function Show-Mayhem($ev, $turns, $def, $kind) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $who = { param($c) "$c".Split('_')[1].Replace('Noah', 'Gustave') }
    $elements = [ordered]@{ fire = 2; ice = 3; lightning = 4; earth = 5; light = 7 }
    $text = @(& $ev '"ev":"skill_text"' | Where-Object { $_.data.on -and $_.data.text -like "skill_mayhem.*" })
    & $say ($text.Count) "Mayhem has its new description"
    $all = @(& $ev '"ev":"hs_mayhem"')
    foreach ($k in $elements.Keys) {
        if ($kind -and $k -ne $kind) { continue }
        $el = $elements[$k]
        $m = @($all | Where-Object { $_.data.element -eq $el }); $at = @($m | ForEach-Object { $_.turn })
        & $say ($m.Count) "Mayhem with 4 $k Stains: $($m.Count) times$(if ($m) { " (turn $($at -join ', '))" })"
        if (-not $m) { foreach ($x in @(& $ev '"ev":"hs_stains"' | Where-Object { $_.data.skill -eq "Mayhem" })) { Write-Host "      stains before: $($x.data.before), after: $($x.data.after)" }; continue }
        $in = { param($name) @(& $ev "`"ev`":`"$name`"" | Where-Object { $_.turn -in $at }) }
        $good = { param($list) $list.Count -and -not @($list | Where-Object { -not $_.data.ok }).Count }
        if ($k -ne "ice") {
            $h = @(& $in "hs_mayhem_hit")
            & $say ($h.Count -eq 4 -and -not @($h | Where-Object { $_.data.element -ne $el }).Count) "   the game's own hits: $($h.Count), as $k, damage times $(@($h | ForEach-Object { [math]::Round($_.data.mult / $_.data.mult_before, 2) } | Sort-Object -Unique) -join ', ')"
        }
        if ($k -eq "fire") {
            $b = @(& $in "hs_mayhem_burn")
            & $say (& $good $b) "   Burn on the target: $(@($b | ForEach-Object { "$($_.data.before) to $($_.data.after) $($_.data.err)" }) -join ', ')"
        }
        if ($k -eq "ice") {
            $st = @(& $in "hs_stun"); $two = @(& $in "hs_second_turn")
            & $say (& $good $st) "   enemies Stunned: $(@($st | Where-Object { $_.data.ok }).Count) of $($st.Count) $(@($st | Where-Object { $_.data.err } | ForEach-Object { $_.data.err } | Sort-Object -Unique) -join ', ')"
            $next = $($turns | Where-Object { $_.turn -gt $at[0] -and -not $_.data.counter } | Select-Object -First 1)
            & $say ($next -and $next.data.actor -like "*Lune*" -and (& $good $two)) "   second turn: after turn $($at[0]) comes $(if ($next) { & $who $next.data.actor } else { 'nobody' })"
            # Each Stunned enemy's next turn must pass without an attack.
            $hit = @($turns | Where-Object { $_.turn -gt $at[0] -and -not $_.data.player } | Group-Object { $_.data.actor } | ForEach-Object { $_.Group[0] })
            $did = @($hit | Where-Object { $t = $_.turn; @($def | Where-Object { $_.turn -eq $t }).Count })
            & $say ($hit.Count -and -not $did) "   enemy turns lost to the Stun: $($hit.Count - $did.Count) of $($hit.Count)$(if ($did) { ' (attacked anyway: turn ' + (@($did | ForEach-Object { $_.turn }) -join ', ') + ')' })"
        }
        if ($k -eq "lightning") {
            $h = @(& $in "hs_mayhem_hits"); $extra = [int](@($h | ForEach-Object { $_.data.bonus } | Measure-Object -Sum)[0].Sum)
            & $say ((& $good $h) -and $h[-1].data.landed -eq $h[-1].data.of + $extra) "   $(if ($h) { "$($h[-1].data.landed) hits: $($h[-1].data.of) planned ($($h[-1].data.own) of the game's own) and $extra from $($h[-1].data.crits) critical hits" } else { 'no hits' })"
            $ap = @(& $in "hs_full_ap")
            & $say (@($ap | Where-Object { -not (@("$($_.data.after)".Split(" ")) -notmatch ":9$") }).Count) "   AP of everybody (spot:AP): $(@($ap | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ')"
        }
        if ($k -eq "earth") {
            $sh = @(& $in "hs_mayhem_shield"); $shell = @(& $in "hs_shell")
            & $say (& $good $sh) "   Shields: $(@($sh | ForEach-Object { "$(& $who $_.data.hero) $($_.data.before) to $($_.data.after)" }) -join ', ')"
            & $say ((& $good $shell) -and $shell.Count -eq 3) "   Shell: $(@($shell | Where-Object { $_.data.ok } | ForEach-Object { & $who $_.data.ally }) -join ', ')"
        }
        if ($k -eq "light") {
            $st = @(& $in "hs_stun"); $hp = @(& $in "hs_mayhem_heal"); $up = @(& $ev '"ev":"hs_mayhem_raised"')
            $down = @(& $ev '"ev":"tr_light_down"' | Where-Object { $_.data.dead })
            & $say ($down.Count -and (& $good $up)) "   fallen first: $($down.Count), standing again at the next turn: $(@($up | Where-Object { $_.data.ok }).Count)"
            & $say (& $good $hp) "   health: $(@($hp | ForEach-Object { "$(& $who $_.data.hero) $([math]::Round($_.data.before)) to $([math]::Round($_.data.after)) of $([math]::Round($_.data.max))" }) -join ', ')"
            & $say ((& $good $st) -and -not $st[0].data.had) "   target Stunned by it: $(@($st | Where-Object { $_.data.ok }).Count) times"
        }
    }
    $lost = @(& $ev '"ev":"tr_enemy_heal"')
    Write-Host "   health the enemies lost (turn it was seen in, place: amount): $(@($lost | ForEach-Object { "$($_.turn), $($_.data.spot): $([math]::Round([double]$_.data.lost))" }) -join ' | ')"
}

# Thunderfall and Electrify: 1 AP for everybody per critical hit; Thermal Transfer: what the doubled Burn takes by the game's own sum.
function Show-Ap($ev) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $stains = @(& $ev '"ev":"hs_stains"'); $ap = @(& $ev '"ev":"hs_ap"')
    foreach ($s in "Thunderfall", "Electrify") {
        $m = @($stains | Where-Object { $_.data.skill -eq $s }); $on = @($m | Where-Object { $_.data.effect })
        $got = @($ap | Where-Object { $_.turn -in @($on | ForEach-Object { $_.turn }) })
        & $say ($on.Count -and $got.Count) "${s}: Stain spent $($on.Count) of $($m.Count) times, 1 AP for everybody $($got.Count) times$(if ($got) { " (spot:AP $($got[0].data.before) to $($got[-1].data.after))" })"
    }
    $mb = @(& $ev '"ev":"hs_mayhem_burn"')
    foreach ($b in $mb) { & $say $b.data.ok "Mayhem: Burn $($b.data.before) to $($b.data.after), takes $([math]::Round($b.data.damage_after)) HP a turn" }
    $burn = @(& $ev '"ev":"hs_burn"')
    & $say ($burn.Count -ge 2 -and $mb.Count) "Thermal Transfer: Burn doubled $($burn.Count) times"
    foreach ($b in $burn) { & $say ($b.data.ok -and $b.data.damage_before -gt 0) "   $($b.data.before) to $($b.data.after) Burn: $([math]::Round($b.data.damage_before)) to $([math]::Round($b.data.damage_after)) HP a turn" }
}

# Wildfire, Rockslide and Rebirth.
function Show-New($ev, $turns) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $name = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    $texts = @(& $ev '"ev":"skill_text"' | Where-Object { $_.data.on -and $_.data.text -match "^skill_(wildfire|rockslide|rebirth)\.Description$" })
    & $say ($texts.Count -ge 3) "New descriptions: $($texts.Count) of 3"
    foreach ($t in $texts) { Write-Host "      $("$($t.data.now)" -replace '<[^>]*>', '' -replace '\s+', ' ')" }
    foreach ($s in "Wildfire", "RockSlide", "Rebirth") {
        $m = @(& $ev '"ev":"hs_stains"' | Where-Object { $_.data.skill -eq $s }); $on = @($m | Where-Object { $_.data.effect })
        & $say ($on.Count) "${s}: spent the right Stains $($on.Count) times$(if ($on) { " (turn $($on[0].turn))" } elseif ($m) { " (before $($m[0].data.before), after $($m[0].data.after))" })"
    }
    $mark = @(& $ev '"ev":"hs_mark"'); $crit = @(& $ev '"ev":"hs_crit"')
    $off = @($crit | Where-Object { [math]::Abs([math]::Abs([double]$_.data.beat - [double]$_.data.beat_before) - 25) -gt 0.01 })
    & $say ($mark.Count -ge 3) "Wildfire: $($mark.Count) enemies marked (places $(@($mark | ForEach-Object { $_.data.spot }) -join ' '))"
    & $say ($crit.Count -and -not $off -and @($crit | ForEach-Object { $_.data.on } | Select-Object -Unique).Count -ge 2) "   +25% critical chance on $($crit.Count) hits, $($off.Count) with another value ($(@($crit | Group-Object { "$("$($_.data.by)".Split('_')[1].Replace('Noah', 'Gustave')) on $($_.data.on)" } | ForEach-Object { "$($_.Name): $($_.Count)" }) -join ', '))"
    $d = @(& $ev '"ev":"hs_defenseless"')
    & $say ($d.Count -and -not @($d | Where-Object { -not $_.data.ok }).Count) "Rockslide: Defenseless $($d.Count) times$(if ($d) { ", $($d[0].data.enemy -replace '^BP_EnemyBattle_|_C$', '') for $($d[0].data.after) turns $($d[0].data.err)" })"
    if ($d) {   # one turn goes at the end of each of its own turns
        $left = @(& $ev '"ev":"coop_enemy_state".*Defenseless' | Where-Object { $_.data.spot -eq $d[0].data.spot -and $_.turn -ge $d[0].turn } | ForEach-Object {
            $n = $_.data.fields.'turns:BP_BattleBuff_Defenseless_C'; "turn $($_.turn): $(if ($null -ne $n) { $n } else { 'gone' })" })
        Write-Host "      turns left: $($left -join ', ')"
    }
    $down = @(& $ev '"ev":"tr_light_down"' | Where-Object { $_.data.dead }); $up = @(& $ev '"ev":"hs_rebirth"')
    & $say ($down.Count -and $up.Count) "Rebirth: fallen first: $($down.Count), revived: $($up.Count)$(if ($up) { " ($($name[[int]$up[0].data.spot]), $([math]::Round($up[0].data.hp)) HP)" })"
    foreach ($s in @("regen", "Regen"), @("shell", "Shell"), @("rush", "Rush")) {
        $g = @(& $ev "`"ev`":`"hs_$($s[0])`"")
        & $say ($g.Count -and -not @($g | Where-Object { -not $_.data.ok }).Count) "   $($s[1]) given $($g.Count) times$(if ($g) { " for $(@($g | ForEach-Object { if ($null -ne $_.data.after) { $_.data.after } else { $_.data.turns } }) -join ', ') turns $($g[0].data.err)" })"
    }
    $h = @(& $ev '"ev":"hs_regen_heal"' | Where-Object { $_.data.amount -gt 0 })
    & $say ($h.Count) "   Regen healed $($h.Count) times: $(@($h | ForEach-Object { "turn $($_.turn) $([math]::Round($_.data.amount)) HP" }) -join ', ')"
    if ($up) { Write-Host "      turns after Rebirth: $(@($turns | Where-Object { $_.turn -gt $up[0].turn } | ForEach-Object { "$($_.data.actor)" -replace '^BP_(EnemyBattle_)?|(_Battle)?_C$', '' -replace 'Noah', 'Gustave' }) -join ', ')" }
}

# Without F7: the mod turns itself on, for nobody else to see, and everything that belongs to co-op works for one player.
function Show-Solo($ev, $turns, $def) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $name = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    $init = @(& $ev '"ev":"coop_init"')
    & $say ($init.Count -eq 1 -and $init[0].data.alone) "the mod turned itself on without F7: $($init.Count) times"
    $open = @(& $ev '"ev":"(coop_steam_lobby|coop_opened_by_f7)"')
    & $say (-not $open.Count) "the game stayed closed to others: $($open.Count) signs of a lobby"
    $texts = @(& $ev '"ev":"skill_text"' | Where-Object { $_.data.on -and $_.data.text -like "*.Description" } | ForEach-Object { $_.data.text } | Select-Object -Unique)
    & $say ($texts.Count -ge 7) "New descriptions: $($texts.Count)"
    $help = @(& $ev '"ev":"balance_extra"' | Where-Object { $_.data.added })
    & $say ($help.Count) "Boss helper: $(@($help | ForEach-Object { $_.data.enemy }) -join ', ')"
    $im = @(& $ev '"ev":"hs_stains"' | Where-Object { $_.data.skill -eq "Immolation" -and $_.data.effect }); $crit = @(& $ev '"ev":"hs_crit"')
    & $say ($im.Count -and $crit.Count) "Immolation: spent the Ice Stain $($im.Count) times, +25% critical chance on $($crit.Count) hits"
    $taunt = @(& $ev '"ev":"hs_taunt"'); $to = @($taunt | Where-Object { $_.data.on -and $_.data.by -ne 2 })
    & $say ($to.Count -and -not @($to | Where-Object { $_.data.to -eq $_.data.by }).Count) "Ice Lance: $($to.Count) taunts, to $(@($to | ForEach-Object { $name[[int]$_.data.to] }) -join ', ')"
    $cur = $null; $good = 0; $self = 0; $left = @()
    foreach ($t in $turns) {
        foreach ($x in @($taunt | Where-Object { $_.turn -le $t.turn } | Select-Object -Last 1)) { $cur = $(if ($x.data.on) { [int]$x.data.to } else { $null }) }
        $spots = @($def | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { [int]$_.data.spot } | Sort-Object -Unique)
        if ($null -eq $cur -or $t.data.player -or $spots.Count -ne 1) { continue }
        if ($spots[0] -eq $cur) { $good++; if ($cur -eq 2 -and $x.data.by -eq 2) { $self++ } } else { $left += "turn $($t.turn) $($t.data.actor) hit $($name[$spots[0]])" }
    }
    & $say ($good -and -not $left) "   attacks on one hero while the taunt was on: $good on the taunted hero, $($left.Count) on another$(if ($left) { ' (' + ($left -join ', ') + ')' })"
    Show-Gustave $ev $taunt $self
}

# Gustave's skills after the two starting ones.
function Show-Gustave($ev, $taunt, $self) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $who = { param($e) "$($e.data.ally)$($e.data.unit)" -replace '^BP_|_Battle_C$', '' -replace 'Noah', 'Gustave' }
    $texts = @(& $ev '"ev":"skill_text"' | Where-Object { $_.data.on -and $_.data.text -match "^skill_(powerful|marking_shot|recovery|from_fire|shatter|strike_storm)\.Description$" })
    & $say ($texts.Count -ge 6) "Gustave's new descriptions: $($texts.Count) of 6"
    foreach ($t in $texts) { Write-Host "      $("$($t.data.now)" -replace '<[^>]*>', '' -replace '\s+', ' ')" }
    foreach ($s in @("Powerful" | Where-Object { $null -ne $taunt }) + @("MarkingShot", "PerfectRecovery", "FromFire", "StrikeStorm", "PerfectBreak")) {
        $n = @(& $ev "`"ev`":`"(tr_action|coop_remote_action)`".*`"${s}_Gustave`"").Count; & $say $n "      $s used $n times"
    }
    if ($null -ne $taunt) {
    $p = @(& $ev '"ev":"hs_powerful"'); $bad = @($p | Where-Object { -not $_.data.ok })
    & $say ($p.Count -and $p.Count % 4 -eq 0 -and -not $bad) "Powerful: on all four heroes, $($p.Count) times in all, $($bad.Count) failed$(if ($bad) { ' (' + $bad[0].data.err + ')' }); the game itself had reached $(@($p | Where-Object { $_.data.before -gt 0 }).Count)"
    $t = @($taunt | Where-Object { $_.data.on -and $_.data.by -eq 2 })
    & $say ($t.Count -and -not @($t | Where-Object { $_.data.to -ne 2 }).Count) "   Gustave taunted $($t.Count) times; attacks on Gustave alone meanwhile: $self"
    }
    $shot = @(& $ev '"ev":"hs_shot"' | Where-Object { $_.data.ok }); $ap = @(& $ev '"ev":"hs_mark_ap"'); $ch = @(& $ev '"ev":"hs_mark_charge"')
    & $say ($shot.Count -and $ap.Count -and -not @($ap | Where-Object { -not $_.data.ok -or $_.data.after -ne [math]::Min($_.data.before + 1, 9) })) "Marking Shot: Marked $($shot.Count) times, 1 AP to an ally $($ap.Count) times ($(@($ap | ForEach-Object { "$(& $who $_) $($_.data.before) to $($_.data.after)" }) -join ', '))"
    & $say ($ch.Count -and -not @($ch | Where-Object { -not $_.data.ok })) "   Gustave's Charges: $(@($ch | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ')"
    $acts = @{}; foreach ($a in @(& $ev '"ev":"(tr_action|coop_remote_action)".*"PerfectRecovery_Gustave"')) { $acts[[int]$a.turn] = 1 }
    $r = @(& $ev '"ev":"hs_regen"' | Where-Object { $acts[[int]$_.turn] })
    & $say ($r.Count -and -not @($r | Where-Object { -not $_.data.ok -or "$($_.data.unit)" -match "Noah" })) "Recovery: Regen to $(@($r | ForEach-Object { & $who $_ }) -join ', ')"
    $h = @(& $ev '"ev":"hs_team_heal"'); $bad = @($h | Where-Object { -not $_.data.ok })
    & $say ($h.Count -and -not $bad) "From Fire: healed $(@($h | ForEach-Object { "$(& $who $_) $([math]::Round($_.data.before)) to $([math]::Round($_.data.after))" }) -join ', ') ($(@($h | ForEach-Object { $_.data.why } | Select-Object -Unique) -join ', ')), $($bad.Count) wrong"
    $c = @(& $ev '"ev":"hs_crit_ap"')
    & $say ($c.Count -and -not @($c | Where-Object { -not $_.data.ok -or $_.data.after -ne [math]::Min($_.data.before + 1, 9) })) "Strike Storm: 1 AP on $($c.Count) critical hits ($(@($c | ForEach-Object { "$(& $who $_) $($_.data.before) to $($_.data.after)" }) -join ', '))"
    $b = @(& $ev '"ev":"hs_break"'); $g = @(& $ev '"ev":"hs_break_gift"'); $bad = @($g | Where-Object { -not $_.data.ok })
    & $say ($b.Count -and $g.Count -eq 3 * $b.Count -and -not $bad) "Shatter: $($b.Count) casts with a Break, gifts to $(@($g | ForEach-Object { $_.data.hero }) -join ', '), $($bad.Count) failed"
}

# The launches of -AllSkills that have a plan ("prep" in the test runner): each turn of a hero starts with what the skill needs.
$then0 = @{ defend = @{ all = @("dodge") } }
function Plan-Skill($hero, $skill, $target = "") { $a = @{ hero = $hero; type = "skill"; skill = $skill; combo = @("perfect", "success") }; if ($target) { $a.target = $target }; $a }
function Plan-Asset($hero, $name) { $dir = $(if ($hero -eq "Frey") { "Gustave/DA_Skill_Gustave" } else { "$hero/Skills/DA_Skill_$hero" }); @{ hero = $hero; skill = "/Game/Gameplay/SkillTree/Content/${dir}_$name.$(($dir -split '/')[-1])_$name" } }
function Plan-Status($unit, $buff, $source, $stacks = 1, $turns = 3) { @{ unit = $unit; buff = $buff; source = $source; stacks = $stacks; turns = $turns } }
function Get-Plan($name) {
    $guard = { param($who, $stance, $words, $hp) $t = @{ target = $who; defend = @{ all = @("dodge"); Maelle = @($words) } }; if ($stance) { $t.stance = $stance }; if ($hp) { $t.hp = $hp }; $t }
    $calm = @((Plan-Skill "Frey" "Combo1_Gustave"), (Plan-Skill "Lune" "Immolation"))
    $of = { param($p, $hero) @($p.acts | Where-Object { $_.hero -eq $hero }) }
    switch ($name) {
        # Both sides: Maelle's and Sciel's launches in one fight, with Lune's skills in place of Immolation again and again.
        "skills1" {
            $m = Get-Plan "maelle1"; $s = Get-Plan "sciel1"
            foreach ($e in $s.prep.Sciel) { $e.Remove("then"); $e.ap = 9 }   # what counts on the enemies' turns is Maelle's
            @{
            text = "Maelle: Offensive Switch, Spark, Swift Stride, Guard Up, Mezzo Forte, Egide. Sciel: Focused Foretell, Twilight Slash, Marking Card, Searing Bond, Spectral Sweep. Lune: Healing Light, Earth Rising, Thunderfall, Electrify, Immolation, Thermal Transfer"
            parts = @("maelle1", "sciel1", "lune1"); ap = 6; done = @{ Maelle = 7 }; limit = 80; crits = @("Combo1_Gustave", "Thunderfall", "Electrify")
            unequip = $m.unequip + @(Plan-Asset "Lune" "IceGust")
            learn = $m.learn + $s.learn + @("HealingLight", "EarthQuake", "Thunderfall", "Electrify", "ThermalTransfer" | ForEach-Object { Plan-Asset "Lune" $_ })
            lune_stains = @(@(5, 5), @(4), @(2), @(2), @(3), @(5, 5))
            acts = @(Plan-Skill "Frey" "Combo1_Gustave") + (& $of $m "Maelle") + (& $of $s "Sciel") + @((Plan-Skill "Lune" "HealingLight" "hero:Maelle"), (Plan-Skill "Lune" "Earthquake"), (Plan-Skill "Lune" "Thunderfall"),
                   (Plan-Skill "Lune" "Electrify"), (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Lune" "ThermalTransfer"), (Plan-Skill "Lune" "Immolation"))
            prep = @{ Maelle = $m.prep.Maelle; Sciel = $s.prep.Sciel }
            # Joining side only, at the start of Gustave's third turn: Twilight Slash has just been played, so the Moon rule is on and there is Foretell. Nobody aims at places 1 and 2 in that turn.
            spoil = @(@{ hero = "Frey"; n = 3; unit = "H1"; fields = @{ "Coop.Parries" = 7; "Coop.TauntTo" = 3 } }, @{ hero = "Frey"; n = 3; unit = "H3"; fields = @{ "Coop.Omen" = 1 } },
                      @{ hero = "Frey"; n = 3; unit = "E1"; fields = @{ "Coop.CritMark" = 1; "Coop.Exposed" = 2; "Coop.OmenTarget" = 1; "Coop.Shot" = 3 } }, @{ hero = "Frey"; n = 3; unit = "E0"; remove = "Foretell" }) } }
        "skills2" {
            $m = Get-Plan "maelle2"
            $m.prep.Maelle[2].then = (& $guard "Maelle" 3 @("parry", "fail") @{ Maelle = 300 }) + @{ shields = @{ Maelle = 0 } }
            $full = @(, (Plan-Status "E0" "Foretell" "H3" 8 99)); $suns = @("Sun", "Sun", "Sun", "Moon")
            @{
            text = "Maelle: the parry count, Fleuret Fury, Percee, Payback, Momentum Strike with Curse. Sciel: Rush, Fortune's Fury, Intervention, a big Twilight. Lune: Wildfire, Rockslide, Mayhem with each kind of Stain"
            parts = @("maelle2", "sciel2", "lune2"); ap = 9; done = @{ Lune = 8; Sciel = 7 }; limit = 100; light_down = "Frey"
            learn = $m.learn + @("SpeedUp", "Intervention", "FortunesFury" | ForEach-Object { Plan-Asset "Sciel" $_ }) + @("Wildfire", "EarthSpike", "Mayhem" | ForEach-Object { Plan-Asset "Lune" $_ })
            lune_stains = @(@(3, 3), @(4, 3, 2), @(2, 2, 2, 2), @(4, 4, 4, 4), @(5, 5, 5, 5), @(7, 7, 7, 7), @(3, 3, 3, 3))   # Ice last: it Stuns everybody, and Lune plays again
            acts = @(Plan-Skill "Frey" "Combo1_Gustave") + (& $of $m "Maelle") +
                   @((Plan-Skill "Sciel" "SpeedUp" "hero:Frey"), (Plan-Skill "Sciel" "GrimPrediction"), (Plan-Skill "Sciel" "FortunesFury" "hero:Frey"), (Plan-Skill "Sciel" "Intervention" "hero:Frey"), (Plan-Skill "Sciel" "FortunesFury" "hero:Maelle"),
                     (Plan-Skill "Sciel" "GrimPrediction"), (Plan-Skill "Sciel" "GrimPrediction")) +
                   @("Wildfire", "RockSlide", "Mayhem", "Mayhem", "Mayhem", "Mayhem", "Mayhem", "Immolation" | ForEach-Object { Plan-Skill "Lune" $_ })
            prep = @{ Maelle = $m.prep.Maelle; Sciel = @(@{}, @{ clear = @("Foretell"); statuses = $full }, @{}, @{ clear = @("Foretell"); statuses = $full }, @{}, @{ cards = $suns }, @{ cards = $suns }) } } }   # twice: cards given while a Twilight is on do not start a new one
        "maelle1" { @{
            text = "Maelle: Offensive Switch, Spark, Swift Stride, Guard Up, Mezzo Forte, Egide"; ap = 6; done = @{ Maelle = 7 }; limit = 80
            unequip = @(Plan-Asset "Maelle" "NEW14_Percee"); learn = @("NEW4_FireRise", "GuardUp", "NEW11_MezzoForte", "NEW7_Egide" | ForEach-Object { Plan-Asset "Maelle" $_ })
            acts = $calm + @((Plan-Skill "Sciel" "Foretelling2"), (Plan-Skill "Maelle" "OffensiveSwitch"), (Plan-Skill "Maelle" "Spark"), (Plan-Skill "Maelle" "FireRise"), (Plan-Skill "Maelle" "GuardUp" "hero:Lune"),
                             (Plan-Skill "Maelle" "MezzoForte" "self"), (Plan-Skill "Maelle" "Egide" "self"), (Plan-Skill "Maelle" "Egide" "allies"))
            prep = @{ Maelle = @(
                @{ clear = @("Burn", "Marked"); then = $then0 },
                @{ clear = @("Burn"); statuses = @(, (Plan-Status "E0" "Burn" "H0" 2)); then = $then0 },
                @{ clear = @("Burn"); statuses = @(, (Plan-Status "E0" "Burn" "H0" 2)); then = $then0 },
                @{ then = $then0 },
                @{ stance = 2; statuses = @((Plan-Status "E*" "Burn" "H0" 2), (Plan-Status "E*" "Marked" "H0")); then = $then0 },
                @{ then = (& $guard "Lune" 3 "parry" @{ Lune = 40; Frey = 40; Sciel = 40 }) },
                @{ then = (& $guard "Frey" 3 "parry" @{ Lune = 40; Frey = 40; Sciel = 40 }) }) } } }
        "maelle2" { @{
            text = "Maelle: the parry count, Fleuret Fury, Percee, Payback, Momentum Strike with Curse"; ap = 9; done = @{ Frey = 7 }; limit = 80
            learn = @("FleuretFury", "MomentumStrike", "NEW13_Payback" | ForEach-Object { Plan-Asset "Maelle" $_ })
            acts = $calm + @((Plan-Skill "Sciel" "Foretelling2"), (Plan-Skill "Maelle" "FleuretFury"), (Plan-Skill "Maelle" "Percee"), (Plan-Skill "Maelle" "Payback"), (Plan-Skill "Maelle" "MomentumStrike"),
                             (Plan-Skill "Maelle" "Percee"), (Plan-Skill "Maelle" "Spark"))
            prep = @{ Maelle = @(
                @{ stance = 3; parries = 5; then = (& $guard "Maelle" 1 "parry") },
                @{ clear = @("Marked"); stance = 3; parries = 10; statuses = @(, (Plan-Status "E0" "Marked" "H0")); then = (& $guard "Maelle" 2 "parry") },
                @{ stance = 3; parries = 20; break = 0; then = (& $guard "Maelle" 3 @("parry", "parry", "fail")) + @{ shields = @{ Maelle = 0 } } },
                @{ clear = @("Marked"); stance = 3; parries = 15; statuses = @(, (Plan-Status "E0" "Marked" "H0")); then = $then0 },
                @{ clear = @("Marked"); stance = 3; parries = 10; then = $then0 },
                @{ then = $then0 }) } } }
        "sciel1" { @{
            text = "Sciel: Focused Foretell, Twilight Slash, Marking Card, Searing Bond, Spectral Sweep"; ap = 9; done = @{ Sciel = 5 }; limit = 65; crits = @("Combo1_Gustave")
            learn = @("new14_ShadowTargeting", "SearingBond", "SpectralSweep" | ForEach-Object { Plan-Asset "Sciel" $_ })
            acts = $calm + @((Plan-Skill "Maelle" "Spark"), (Plan-Skill "Sciel" "Foretelling2"), (Plan-Skill "Sciel" "GrimPrediction"), (Plan-Skill "Sciel" "ShadowTargeting"), (Plan-Skill "Sciel" "SearingBond"), (Plan-Skill "Sciel" "SpectralSweep"))
            prep = @{ Sciel = @(
                @{ clear = @("Foretell"); then = $then0 },
                @{ clear = @("Foretell"); statuses = @(, (Plan-Status "E0" "Foretell" "H3" 8 99)); then = $then0 },
                @{ clear = @("Foretell", "Marked"); then = $then0 },
                @{ clear = @("Foretell"); statuses = @(, (Plan-Status "E*" "Burn" "H1" 1 9)); then = $then0 },
                @{ clear = @("Foretell"); then = $then0 }) } } }
        "sciel2" { @{
            text = "Sciel: Rush, Intervention, Fortune's Fury in Twilight"; ap = 9; done = @{ Sciel = 5 }; limit = 65
            learn = @("SpeedUp", "Intervention", "FortunesFury" | ForEach-Object { Plan-Asset "Sciel" $_ })
            acts = $calm + @((Plan-Skill "Maelle" "Spark"), (Plan-Skill "Sciel" "SpeedUp" "hero:Frey"), (Plan-Skill "Sciel" "GrimPrediction"), (Plan-Skill "Sciel" "Intervention" "hero:Frey"), (Plan-Skill "Sciel" "FortunesFury" "hero:Frey"), (Plan-Skill "Sciel" "FortunesFury" "hero:Maelle"))
            prep = @{ Sciel = @(
                @{ then = $then0 },
                @{ clear = @("Foretell"); statuses = @(, (Plan-Status "E0" "Foretell" "H3" 8 99)); then = $then0 },
                @{ clear = @("Foretell"); statuses = @(, (Plan-Status "E0" "Foretell" "H3" 8 99)); then = $then0 },
                @{ cards = @("Sun", "Moon"); then = $then0 },
                @{ cards = @("Sun", "Moon"); then = $then0 }) } } }
        "rest" {
            $low = { param($who, $stance, $word, $more) $t = (& $guard $who $stance $word @{ Lune = 100; Sciel = 100 }); foreach ($k in $more.Keys) { $t[$k] = $more[$k] }; $t }
            $up = @{ raise = $true }
            @{
            text = "what was left open: Gustave's other skills, Rebirth, Fortune's Fury, Intervention, Swift Stride, SOS Shell, Perilous Parry's AP, the parry count lost"
            ap = 8; done = @{ Frey = 5; Maelle = 4 }; limit = 65; fake = "fail"; crits = @("StrikeStorm_Gustave"); light_down = "Frey"
            lune_stains = @(@(3), @(3), @(4, 4, 4), @(3), @(3)); pictos = @{ Lune = @("SosShell"); Maelle = @("ManOfParry") }
            unequip = @((Plan-Asset "Frey" "Combo1"), (Plan-Asset "Frey" "UnleashCharge"))
            learn = @("MarkingShot", "PerfectRecovery", "FromFire", "Strikestorm", "PerfectBreak" | ForEach-Object { Plan-Asset "Frey" $_ }) + @((Plan-Asset "Lune" "Rebirth"), (Plan-Asset "Maelle" "NEW4_FireRise"), (Plan-Asset "Sciel" "Intervention"), (Plan-Asset "Sciel" "FortunesFury"))
            acts = @((Plan-Skill "Frey" "MarkingShot_Gustave"), (Plan-Skill "Frey" "FromFire_Gustave"), (Plan-Skill "Frey" "StrikeStorm_Gustave"), (Plan-Skill "Frey" "PerfectRecovery_Gustave" "self"), (Plan-Skill "Frey" "PerfectBreak_Gustave"),
                     (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Lune" "Rebirth" "hero:Frey"), (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Lune" "Immolation"),
                     (Plan-Skill "Maelle" "FireRise"), (Plan-Skill "Maelle" "FireRise"), (Plan-Skill "Maelle" "FireRise"), (Plan-Skill "Maelle" "Spark"),
                     (Plan-Skill "Sciel" "Foretelling2"), (Plan-Skill "Sciel" "GrimPrediction"), (Plan-Skill "Sciel" "FortunesFury" "hero:Frey"), (Plan-Skill "Sciel" "Intervention" "hero:Frey"), (Plan-Skill "Sciel" "Foretelling2"))
            prep = @{
                start = (& $guard "Frey" 0 "dodge" @{ Lune = 100; Sciel = 100 })
                Frey = @($up, @{ raise = $true; statuses = @(, (Plan-Status "E0" "Burn" "H0" 2)); hp = @{ Lune = 40; Maelle = 40; Sciel = 40; Frey = 40 } }, $up, $up, @{ raise = $true; break = 0 })
                Maelle = @(
                    @{ then = (& $low "Lune" 1 "dodge" @{}) },
                    @{ then = (& $low "Maelle" 1 "parry" @{ ap = 5 }) },
                    @{ then = (& $low "Maelle" 2 "parry" @{ ap = 5 }) },
                    @{ parries = 5; then = (& $low "Maelle" 3 "fail" @{ shields = @{ Maelle = 0 }; hp = @{ Lune = 100; Sciel = 100; Maelle = 300 } }) })   # twice a hit of up to 130 must not take Maelle down
                Sciel = @(@{}, @{}, @{}, @{ statuses = @(, (Plan-Status "E0" "Foretell" "H3" 8 99)) }) } } }
        "twilight" {
            # Cards given at the start of one turn bring Twilight at the start of the next, and it is over at the start of the one after that. So: a hit without, a hit with, and so on.
            $calm3 = @{ clear = @("Foretell"); raise = $true; then = (& $guard "Frey" 0 "dodge" @{ Lune = 100; Sciel = 100 }) }
            $with = { param($n) $t = @{} + $calm3; $t.cards = @($n); $t }
            @{
            text = "how big the Twilight bonus is: Sciel's same basic attack without Twilight, and in Twilight from 1 Sun and 1 Moon, 3 Suns and 1 Moon, 1 Sun and 3 Moons"; ap = 5; done = @{ Sciel = 8 }; limit = 85
            acts = @((Plan-Skill "Frey" "Combo1_Gustave"), (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Maelle" "Spark"), @{ hero = "Sciel"; type = "attack"; combo = @("perfect", "success") })
            prep = @{
                start = $calm3.then
                Sciel = @((& $with @("Sun", "Moon")), $calm3, $calm3, (& $with @("Sun", "Sun", "Sun", "Moon")), $calm3, $calm3, (& $with @("Sun", "Moon", "Moon", "Moon")), $calm3) } } }
        "pictos" {
            $tint = @{ hero = "Frey"; type = "item"; item = "Consumable_Health_Level0"; target = "hero:Lune" }
            $marked = @{ clear = @("Marked"); statuses = @(, (Plan-Status "E0" "Marked" "H0")); hp = @{ Lune = 30 }; raise = $true }
            @{
            text = "the nine pictos"; ap = 5; done = @{ Frey = 5 }; limit = 65; fake = "fail"; items = @{ Consumable_Health_Level0 = 3 }
            pictos = @{ Frey = @("RewardingMark", "HealingMark", "EnergyBreak", "CleansingTint"); Maelle = @("BootyHunter", "Teamwork", "ManOfParry"); Lune = @("SosShell"); Sciel = @("DeathBombPhysical") }
            acts = @((Plan-Skill "Frey" "Combo1_Gustave"), (Plan-Skill "Frey" "UnleashCharge"), $tint, (Plan-Skill "Frey" "Combo1_Gustave"), (Plan-Skill "Frey" "Combo1_Gustave"),
                     (Plan-Skill "Lune" "Immolation"), (Plan-Skill "Sciel" "Foretelling2"),
                     @{ hero = "Maelle"; type = "attack" }, @{ hero = "Maelle"; type = "attack"; target = "enemy:1" }, @{ hero = "Maelle"; type = "attack" }, @{ hero = "Maelle"; type = "attack" }, @{ hero = "Maelle"; type = "attack" })
            prep = @{
                Frey = @($marked, @{ break = 0 },
                    @{ hp = @{ Lune = 30 }; statuses = @((Plan-Status "H0" "Burn" "E0" 2), (Plan-Status "H1" "Powerless" "E0"), (Plan-Status "H3" "Defenseless" "E0")) },
                    @{ down = "Sciel" }, $marked)
                Maelle = @(@{ then = (& $guard "Maelle" 0 "parry") }, @{ kill = 1; then = (& $guard "Maelle" 0 "parry") }, @{ then = (& $guard "Lune" 0 "dodge" @{ Lune = 55 }) },
                    @{ then = (& $guard "Maelle" 0 "parry") }, @{ then = $then0 }) } } }
    }
}

# What such a launch showed. Every effect is looked for, since one that never came on leaves no line of its own.
function Show-Plan($ev, $turns, $def, $name, $plan) {
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $who = { param($c) "$c" -replace '^BP_(EnemyBattle_)?|(_Battle)?_C$', '' -replace 'Noah', 'Gustave' }
    $spots = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    $get = { param($n) @(& $ev "`"ev`":`"$n`"") }
    $good = { param($list) $list.Count -gt 0 -and -not @($list | Where-Object { $_.data.ok -eq $false }).Count }
    $used = { param($skill) @(& $ev '"ev":"(tr_action|coop_remote_action)"' | Where-Object { $_.data.secondary -eq $skill }) }   # by this game's heroes or the other player's
    $why = { param($list) $b = @($list | Where-Object { $_.data.ok -eq $false }); if ($b) { " ($($b.Count) failed: $($b[0].data | ConvertTo-Json -Compress))" } }
    $at = { param($list) if ($list) { " (turn $(@($list | ForEach-Object { $_.turn } | Sort-Object -Unique) -join ', '))" } }
    Write-Host "   This launch: $($plan.text)"
    # What the test itself had to do first.
    foreach ($h in @($plan.prep.Keys | Where-Object { $_ -ne "start" })) { $n = @(& $get "tr_prep" | Where-Object { $_.data.hero -eq $h -and $_.data.has }).Count; & $say ($n -eq $plan.prep[$h].Count) "test: $n of $($plan.prep[$h].Count) prepared turns of $($h -replace 'Frey', 'Gustave') were played" }
    foreach ($t in "tr_status", "tr_stance", "tr_parries", "tr_card", "tr_item", "tr_learn", "tr_raise", "tr_down") { $b = @(& $get $t | Where-Object { -not $_.data.ok }); if ($b) { & $say $false "test: $t failed $($b.Count) times: $($b[0].data | ConvertTo-Json -Compress)" } }
    foreach ($b in @(& $get "tr_action_fallback")) { & $say $false "test: $($b.data.hero) could not use $($b.data.secondary) in turn $($b.turn): $($b.data.why)" }
    foreach ($b in @(& $get "coop_remote_action_invalid")) { & $say $false "test: $(& $who $b.data.hero) could not use $($b.data.secondary) in turn $($b.turn), AP $($b.data.ap) of $($b.data.cost)" }
    $texts = @(& $get "skill_text" | Where-Object { $_.data.on -and "$($_.data.text)" -match '\.Description$|^picto_' } | ForEach-Object { "$($_.data.text)" -replace '\.Description$|@.*$', '' } | Sort-Object -Unique)
    if (-not $isHost -and $plan.pictos) {
        $p = @(& $get "coop_start_pictos" | Where-Object { $_.data.match -and $_.data.added -gt 0 }); & $say ($p.Count -eq $plan.pictos.Count) "the mod gave the host's pictos to $($p.Count) of $($plan.pictos.Count) heroes before the fight ($(@($p | ForEach-Object { "$(& $who $_.data.hero) $($_.data.added)" }) -join ', '))"
    }
    $words = { param($list) $miss = @($list | Where-Object { $texts -notcontains $_ }); & $say (-not $miss) "new descriptions: $(@($list).Count - $miss.Count) of $(@($list).Count)$(if ($miss) { ", missing: $($miss -join ', ')" })" }
    $parry = @(& $get "hs_parry"); $taunt = @(& $get "hs_taunt")
    $sos = { $s = @(& $get "pi_sos_shell"); $g = @(& $get "hs_shell" | Where-Object { $_.turn -in @($s | ForEach-Object { $_.turn }) }); & $say ($s -and (& $good $g)) "SOS Shell: came on $($s.Count) times, also for $(@($g | ForEach-Object { & $who $_.data.ally }) -join ', ')$(& $why $g)" }
    $swift = { $s = @(& $get "hs_swift_ap"); & $say ($s -and -not @($s | Where-Object { $_.data.after -ne [math]::Min(9, $_.data.before + [math]::Max(0, 2 - $_.data.game_gave)) }).Count) "Swift Stride on an ally's Burn: $(if ($s) { @($s | ForEach-Object { "the game gave $($_.data.game_gave) AP back, then $($_.data.before) to $($_.data.after)" }) -join '; ' } else { 'never' })" }
    $perilous = { $g = @(& $get "pi_parry_ap"); & $say (@($g | Where-Object { $_.data.game -gt $_.data.now }).Count -and (& $good $g)) "   Perilous Parry's own AP taken away: $(@($g | ForEach-Object { "$($_.data.before) to $($_.data.now), the game had made it $($_.data.game)" }) -join '; ')$(& $why $g)" }
    switch ($(if ($plan.parts) { $plan.parts } else { $name })) {
        "lune1" {
            & $words @("skill_healing_light", "skill_earth_rising", "skill_thunderfall", "skill_electrify", "skill_immolation", "skill_thermal_transfer")
            foreach ($x in @("HealingLight", "hs_regen", "Regen"), @("Earthquake", "hs_shell", "Shell for an ally"), @("Thunderfall", "hs_ap", "1 AP for everybody"), @("Electrify", "hs_ap", "1 AP for everybody"), @("Immolation", "hs_mark", "burning enemy marked"), @("ThermalTransfer", "hs_burn", "Burn doubled")) {
                $st = @(& $get "hs_stains" | Where-Object { $_.data.skill -eq $x[0] -and $_.data.effect }); $g = @(& $get $x[1] | Where-Object { $_.turn -in @($st | ForEach-Object { $_.turn }) })
                & $say ($st -and (& $good $g)) "$($x[0]): spent its Stains $($st.Count) times$(& $at $st), $($x[2]): $($g.Count) times$(& $why $g)"
            }
            $c = @(& $get "hs_crit"); & $say ($c -and -not @($c | Where-Object { [math]::Abs([math]::Abs([double]$_.data.beat - [double]$_.data.beat_before) - 25) -gt 0.01 })) "   Immolation: +25% critical chance on $($c.Count) hits"
        }
        "lune2" {
            & $words @("skill_wildfire", "skill_rockslide", "skill_mayhem")
            foreach ($x in @("Wildfire", "hs_mark", "burning enemies marked"), @("RockSlide", "hs_defenseless", "Defenseless")) {
                $st = @(& $get "hs_stains" | Where-Object { $_.data.skill -eq $x[0] -and $_.data.effect }); $g = @(& $get $x[1] | Where-Object { $_.turn -in @($st | ForEach-Object { $_.turn }) })
                & $say ($st -and (& $good $g)) "$($x[0]): spent its Stains $($st.Count) times$(& $at $st), $($x[2]): $($g.Count) times$(& $why $g)"
            }
            Show-Mayhem $ev $turns $def ""
        }
        "twilight" {
            # Critical hits are left out, and hits are compared by their place in the attack.
            $hits = @(& $get "tr_hero_hit" | Where-Object { $_.data.by -eq "Sciel" -and $_.data.dealt -gt 0 }); $base = @{}; $rows = @()
            foreach ($t in @($hits | Group-Object turn)) {
                $i = 0; $list = @($t.Group | ForEach-Object { $i++; @{ place = $i; dealt = [double]$_.data.dealt; crit = $_.data.critical } })
                $d = $t.Group[0].data; $rows += @{ turn = $t.Name; twilight = $d.twilight -gt 0; sun = $d.sun; moon = $d.moon; hits = $list }
            }
            foreach ($r in $rows) { if (-not $r.twilight) { foreach ($h in $r.hits) { if (-not $h.crit) { $base[$h.place] = @($base[$h.place] | Where-Object { $_ }) + @($h.dealt) } } } }
            foreach ($r in $rows) {
                $x = @($r.hits | Where-Object { -not $_.crit -and $base[$_.place] } | ForEach-Object { $_.dealt / ($base[$_.place] | Measure-Object -Average).Average })
                Write-Host "      turn $($r.turn), $(if ($r.twilight) { "Twilight ($($r.sun) Sun, $($r.moon) Moon still there)" } else { 'no Twilight' }): $(@($r.hits | ForEach-Object { "$([math]::Round($_.dealt))$(if ($_.crit) { ' critical' })" }) -join ', ')$(if ($x) { ", times $([math]::Round(($x | Measure-Object -Average).Average, 2))" })"
            }
            $in = @($rows | Where-Object { $_.twilight }); & $say ($in.Count -ge 3 -and $base.Count) "Sciel's own hits: $($in.Count) turns in Twilight (wanted: 3), $(@($rows).Count - $in.Count) without"
            foreach ($m in @($hits | Where-Object { $_.data.twilight -gt 0 } | Group-Object turn)) { Write-Host "      what the game multiplied by in turn $($m.Name): $($m.Group[0].data.modifiers | ConvertTo-Json -Compress)" }
            foreach ($t in @(& $get "hs_twilight" | Where-Object { $_.data.on })) { Write-Host "      the mod gave allies $([math]::Round(100 * $t.data.bonus))% in turn $($t.turn)" }
        }
        "rest" {
            & $words @("skill_marking_shot", "skill_recovery", "skill_from_fire", "skill_shatter", "skill_strike_storm", "skill_swift_stride", "skill_intervention", "skill_fortunes_fury", "picto_SosShell", "picto_ManOfParry")
            Show-Gustave $ev $null 0
            $down = @(& $get "tr_light_down" | Where-Object { $_.data.dead }); $up = @(& $get "hs_rebirth")
            & $say ($down -and $up) "Rebirth: fallen first: $($down.Count), revived: $(if ($up) { "$($spots[[int]$up[0].data.spot]), $([math]::Round($up[0].data.hp)) HP" } else { 'nobody' })"
            foreach ($s in @("regen", "Regen"), @("shell", "Shell"), @("rush", "Rush")) { $g = @(& $get "hs_$($s[0])" | Where-Object { $up -and $_.turn -eq $up[0].turn }); & $say (& $good $g) "   $($s[1]) given $($g.Count) times$(& $why $g)" }
            $h = @(& $get "hs_regen_heal" | Where-Object { $_.data.amount -gt 0 }); & $say ($h) "   Regen healed $($h.Count) times: $(@($h | ForEach-Object { "turn $($_.turn) $([math]::Round($_.data.amount)) HP" }) -join ', ')"
            $i = @(& $get "hs_intervention"); $c = @(& $used "Intervention")
            $next = $(if ($c) { $turns | Where-Object { $_.turn -gt $c[0].turn -and -not $_.data.counter } | Select-Object -First 1 })
            & $say ($i -and $i[0].data.ally -like "*Noah*" -and $next -and $next.data.actor -like "*Noah*") "Intervention: sent in $(if ($i) { & $who $i[0].data.ally } else { 'nobody' }) (wanted Gustave), the next turn was $(if ($next) { & $who $next.data.actor } else { 'none' })'s"
            $two = @(& $get "hs_omen_damage" | Where-Object { $_.data.doubled }); & $say ($two) "   double bonus for the first Foretell they use up: $($two.Count) times"
            $f = @(& $get "hs_fury"); & $say (& $good $f) "Fortune's Fury in Twilight: $(@($f | ForEach-Object { "$($_.data.class) for $($spots[[int]$_.data.first]) and $($spots[[int]$_.data.second])" }) -join ', ')$(& $why $f)"
            foreach ($t in @(& $get "hs_twilight" | Where-Object { $_.data.on })) { Write-Host "      Twilight in turn $($t.turn)" }
            & $swift
            & $sos
            & $perilous
            $l = @(& $get "hs_parry_lost"); & $say ($l) "Hit taken: the parry count was lost $($l.Count) times$(if ($l) { " (was $(@($l | ForEach-Object { $_.data.parries }) -join ', '))" })"
        }
        "maelle1" {
            & $words @("skill_offensive_switch", "skill_spark", "skill_swift_stride", "skill_guard_up", "skill_mezzo_forte", "skill_egide")
            $e = @(& $get "hs_exposed"); $n = @(& $get "hs_next_hit")
            & $say ($e -and $n -and @($n | Where-Object { $_.data.critical }).Count -eq $n.Count) "Offensive Switch: target opened $($e.Count) times, the next ally's hit was critical $(@($n | Where-Object { $_.data.critical }).Count) of $($n.Count) times ($(@($n | ForEach-Object { & $who $_.data.by }) -join ', '))"
            $s = @(& $get "hs_spark_burn"); & $say (& $good $s) "Spark: Burn on a second enemy $($s.Count) times$(if ($s) { ", $(& $who $s[0].data.enemy) $($s[0].data.before) to $($s[0].data.after)" })$(& $why $s)"
            & $swift
            $g = @(& $used "GuardUp"); $sh = @(& $get "hs_shell" | Where-Object { $_.turn -in @($g | ForEach-Object { $_.turn }) })
            & $say ($sh.Count -eq 4 -and (& $good $sh)) "Guard Up: Shell on $($sh.Count) of 4 heroes, the game itself had reached $(@($sh | Where-Object { $_.data.before -gt 0 }).Count)$(& $why $sh)"
            $on = @($taunt | Where-Object { $_.data.on -and $_.data.by -eq 1 }); $pick = @(& $get "hs_target")
            & $say ($on -and $pick -and -not @($pick | Where-Object { $_.data.now -ne 1 }).Count) "   taunt onto Maelle: $($on.Count) times, $($pick.Count) enemy choices sent to Maelle, $(@($pick | Where-Object { $_.data.wanted -ne 1 }).Count) of them wanted another hero"
            $m = @(& $get "hs_mezzo"); $f = @(& $get "hs_mezzo_forte"); $two = @(& $get "hs_second_turn")
            & $say (@($m | Where-Object { $_.data.effect }).Count) "Mezzo Forte: all enemies burning and Marked, in Defensive: $(if ($m) { "$($m[0].data.effect), stance $($m[0].data.stance)" } else { 'not used' })"
            $next = $(if ($m) { $turns | Where-Object { $_.turn -gt $m[0].turn -and -not $_.data.counter } | Select-Object -First 1 })
            & $say ((& $good $f) -and $next -and $next.data.actor -like "*Maelle*") "   Virtuose $(if ($f) { "stance $($f[0].data.before) to $($f[0].data.after)" } else { 'not given' }), next turn: $(if ($next) { & $who $next.data.actor } else { 'none' })$(& $why $two)"
            $c = @($parry | Where-Object { $_.data.for -ge 0 }); $h = @(& $get "hs_egide_heal")
            & $say ($c) "Egide: Maelle parried for $($c.Count) hits aimed at an ally ($(@($c | ForEach-Object { $spots[[int]$_.data.for] }) -join ', ')), $(@($parry).Count) parries in all"
            & $say (& $good $h) "   each heals that ally: $(@($h | ForEach-Object { "$($spots[[int]$_.data.spot]) $([math]::Round($_.data.before)) to $([math]::Round($_.data.after))" }) -join ', ')$(& $why $h)"
        }
        "maelle2" {
            & $words @("skill_fleuret_fury", "skill_percee", "skill_payback", "skill_momentum_strike")
            $cost = @(& $get "hs_parry_skill"); $dmg = @(& $get "hs_parry_damage")
            foreach ($x in @("FleuretFury", 5, 0), @("Percee", 10, 2), @("Payback", 20, 4), @("MomentumStrike", 15, 3)) {
                $u = @($cost | Where-Object { $_.data.skill -eq $x[0] -and $_.data.spent -eq $x[1] }); $d = @($dmg | Where-Object { $_.turn -in @($u | ForEach-Object { $_.turn }) })
                & $say ($u -and (-not $x[2] -or ((& $good $d) -and [math]::Abs($d[0].data.mult / $d[0].data.mult_before - $x[2]) -lt 0.01))) "$($x[0]): spent $($x[1]) parries $($u.Count) times$(if ($x[2]) { ", damage times $(if ($d) { [math]::Round($d[0].data.mult / $d[0].data.mult_before, 2) } else { '?' }) (wanted $($x[2])$(if ($x[2] -ne 4) { ' on top of the game''s double for a Mark' }))" })$(if (-not $u) { @($cost | Where-Object { $_.data.skill -eq $x[0] } | ForEach-Object { ' ' + ($_.data | ConvertTo-Json -Compress) }) -join '' })"
            }
            $s = @(& $get "hs_fleuret_shields"); & $say (& $good $s) "   Fleuret Fury: Shields for Maelle $(@($s | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ')$(& $why $s)"
            $b = @(& $get "hs_payback_break"); & $say (& $good $b) "   Payback: Break on the target$(if ($b) { ", done by $(if ($b[0].data.by_us) { 'the mod' } else { 'the skill itself' })" })$(& $why $b)"
            $c = @(& $get "hs_curse"); & $say (& $good $c) "   Momentum Strike: Curse on Maelle$(if ($c) { " for $($c[0].data.after) turns, this one counted" })$(& $why $c)"
            if ($c) {
                $dead = @(& $get "tr_death" | Where-Object { $_.data.who -like "*Maelle*" -and $_.turn -gt $c[0].turn } | Select-Object -First 1)
                $own = $(if ($dead) { @($turns | Where-Object { $_.turn -gt $c[0].turn -and $_.turn -le $dead[0].turn -and $_.data.actor -like "*Maelle*" -and -not $_.data.counter }).Count })
                & $say ($dead -and $own -eq 3) "   the Curse took Maelle at the start of own turn $(if ($dead) { $own } else { '?' }) after it (wanted: 3, so two whole turns to clear it)"
            }
            $no = @($cost | Where-Object { $_.data.skill -eq "Percee" -and -not $_.data.marked }); & $say ($no -and -not @($no | Where-Object { $_.data.spent }).Count) "Percee without a Mark: spent nothing $($no.Count) times"
            $o = @(& $get "hs_parry_burn"); & $say (& $good $o) "Parry in Offensive: Burn on the attacker $($o.Count) times for $(@($parry | Where-Object { $_.data.stance -eq 1 }).Count) parries$(& $why $o)"
            $s = @(& $get "hs_counter_shield"); & $say (& $good $s) "Counter in Defensive: Shield for an ally $($s.Count) times ($(@($s | ForEach-Object { $spots[[int]$_.data.spot] }) -join ', ')), $(@($parry | Where-Object { $_.data.stance -eq 2 }).Count) parries$(& $why $s)"
            $v = @($parry | Where-Object { $_.data.stance -eq 3 }); & $say ($v) "Parry in Virtuose: count went to $(@($v | ForEach-Object { $_.data.parries }) -join ', ')"
            $l = @(& $get "hs_parry_lost"); & $say ($l) "Hit taken: the count was lost $($l.Count) times$(if ($l) { " (was $(@($l | ForEach-Object { $_.data.parries }) -join ', '))" })"
        }
        { $_ -like "sciel*" } {
            $part = $_
            $omen = @(& $get "hs_omen"); $plant = @(& $get "hs_foretell"); $pop = @(& $get "hs_foretell_used"); $blow = @(& $get "hs_omen_damage")
            $after = { param($skill, $list) $o = @($omen | Where-Object { $_.data.skill -eq $skill } | Select-Object -First 1); if ($o) { $end = @($omen | Where-Object { $_.turn -gt $o[0].turn } | Select-Object -First 1); $list | Where-Object { $_.turn -gt $o[0].turn -and (-not $end -or $_.turn -lt $end[0].turn) } } }
            $rule = { param($skill, $want) $o = @($omen | Where-Object { $_.data.skill -eq $skill }); & $say ($o -and $o[0].data.after -eq $want) "${skill}: brings $(if ($o) { @('nothing', 'Sun', 'Moon')[[int]$o[0].data.after] } else { 'nothing, not used' }) (wanted $(@('', 'Sun', 'Moon')[$want])), the game gave Sun $(if ($o) { $o[0].data.sun_given }) Moon $(if ($o) { $o[0].data.moon_given })" }
            $planted = { param($skill, $n, $what, $label) $p = @(& $after $skill $plant | Where-Object { $_.data.wanted -eq $n -and $_.data.why -like $what }); & $say (@($p | Where-Object { $_.data.after -gt $_.data.before -or $_.data.before -eq $_.data.most }).Count) "   $label, $n Foretell: $($p.Count) times$(if ($p) { ", $($p[0].data.before) to $($p[0].data.after) of $($p[0].data.most) $($p[0].data.err)" })" }
            if ($part -eq "sciel1") {
                & $words @("skill_focused_foretell", "skill_twilight_slash", "skill_marking_card", "skill_searing_bond", "skill_spectral_sweep")
                & $rule "Foretelling2" 1; & $planted "Foretelling2" 2 "hit" "ally skill hits on its target"
                $h = @(& $get "hs_omen_heal"); & $say (@($h | Where-Object { $_.data.after -gt $_.data.before }).Count) "   the ally is healed for it: $($h.Count) times$(if ($h) { ", $(& $who $h[0].data.hero) $([math]::Round($h[0].data.before)) to $([math]::Round($h[0].data.after))" })"
                & $rule "GrimPrediction" 2
                $b = @($plant | Where-Object { $_.data.why -like "half*" }); & $say (@($b | Where-Object { $_.data.after -gt $_.data.before }).Count) "   half of the Foretell came back: $(@($b | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ')"
                & $rule "ShadowTargeting" 1; & $planted "ShadowTargeting" 5 "hit" "the hit that uses up its Mark"
                & $rule "SearingBond" 1; & $planted "SearingBond" 2 "hit" "Fire hits"; & $planted "SearingBond" 2 "burning too" "the other burning enemies"
                & $rule "SpectralSweep" 1; & $planted "SpectralSweep" 3 "hit" "critical hits"
            } else {
                & $words @("skill_sciel_rush", "skill_intervention", "skill_fortunes_fury")
                $r = @(& $get "hs_rush"); & $say ($r.Count -ge 4 -and (& $good $r)) "Rush: on $($r.Count) of 4 heroes, the game itself had reached $(@($r | Where-Object { $_.data.before -gt 0 }).Count)$(& $why $r)"
                & $rule "SpeedUp" 1; & $rule "Intervention" 2
                $i = @(& $get "hs_intervention"); $two = @($blow | Where-Object { $_.data.doubled })
                & $say ($i -and $i[0].data.ally -like "*Noah*") "Intervention: sent in $(if ($i) { & $who $i[0].data.ally } else { 'nobody' }) (wanted Gustave)"
                & $say ($two) "   double bonus for the first Foretell they use up: $($two.Count) times"
                $f = @(& $get "hs_fury"); & $say (& $good $f) "Fortune's Fury in Twilight: $(@($f | ForEach-Object { "$($_.data.class) for $($spots[[int]$_.data.first]) and $($spots[[int]$_.data.second])" }) -join ', ')$(& $why $f)"
            }
            $p = @($blow | Where-Object { $_.data.pops })
            & $say ((& $good $pop) -and $p) "Moon: ally hits used up a Foretell $($pop.Count) times, damage raised $($p.Count) times$(if ($p) { ", times $(@($p | ForEach-Object { [math]::Round($_.data.mult / $_.data.mult_before, 2) } | Sort-Object -Unique) -join ', ')" })$(& $why $pop)"
            $t = @(& $get "hs_twilight" | Where-Object { $_.data.on }); $tb = @($blow | Where-Object { $_.data.twilight -gt 0 })
            & $say ($t) "Twilight: came $($t.Count) times$(& $at $t)$(if ($t) { ", bonus $(@($t | ForEach-Object { "$([math]::Round(100 * $_.data.bonus))% (the game says $($_.data.game_says), duration $($_.data.duration))" }) -join ', ')" })"
            & $say ($tb) "   allies' hits raised by it: $($tb.Count)"
            if ($name -eq "skills2") { & $say (@($t | Where-Object { $_.data.cards -ge 4 -and $_.data.bonus -eq 1 }).Count -and -not @($t | Where-Object { [math]::Abs($_.data.bonus - [math]::Min([double]1, 0.25 * $_.data.cards)) -gt 0.001 }).Count) "   25% per card that went in, up to 100%: $(@($t | ForEach-Object { "$($_.data.cards) cards $(100 * $_.data.bonus)%" }) -join ', ')" }
        }
        "pictos" {
            & $words @("RewardingMark", "BootyHunter", "EnergyBreak", "SosShell", "HealingMark", "CleansingTint", "Teamwork", "DeathBombPhysical", "ManOfParry" | ForEach-Object { "picto_$_" })
            foreach ($e in @(& $get "tr_pictos")) { & $say ($e.data.given -eq $e.data.wanted) "$("$($e.data.hero)" -replace 'Frey', 'Gustave') wears $($e.data.given) of $($e.data.wanted): $($e.data.classes) $($e.data.failed)" }
            $w = @(& $get "pi_worn"); $n = @($w | ForEach-Object { "$($_.data.pictos)".Split(" ") }).Count; & $say ($n -eq 9) "the mod sees $n of 9 pictos: $(@($w | ForEach-Object { "$(& $who $_.data.hero): $($_.data.pictos)" }) -join '; ')"
            $ap = @(& $get "pi_ap"); $ally = @(& $get "pi_ally_ap")
            foreach ($x in @("RewardingMark", "Rewarding Mark", 1), @("BootyHunter", "Dead Energy II", 3), @("EnergyBreak", "Energising Break", 3)) {
                $a = @($ap | Where-Object { $_.data.picto -eq $x[0] }); $g = @($ally | Where-Object { $a -and $_.turn -eq $a[0].turn })
                & $say ($a -and $g.Count -ge $x[2] -and -not @($g | Where-Object { -not $_.data.ok -or $_.data.after -ne [math]::Min(9, $_.data.before + 1) }).Count) "$($x[1]): came on $($a.Count) times, 1 AP to $(@($g | ForEach-Object { "$(& $who $_.data.ally) $($_.data.before) to $($_.data.after)" }) -join ', ')"
            }
            # SOS Shell never came on in this launch, Lune is not left low enough by a hit: the "rest" launch shows it.
            $m = @(& $get "pi_healing_mark_goes"); $g = @(& $get "pi_healing_mark"); & $say ($m -and (& $good $g)) "Healing Mark: came on $($m.Count) times, healed $(@($g | ForEach-Object { "$(& $who $_.data.ally) $([math]::Round($_.data.before)) to $([math]::Round($_.data.after))" }) -join ', ')$(& $why $g)"
            $i = @(& $get "pi_item"); $g = @(& $get "pi_cleanse"); $off = @($g | Where-Object { $_.data.gone })
            & $say (@($i | Where-Object { $_.data.cleanses }).Count -and $off.Count -ge 3 -and -not @($off | Where-Object { $_.data.gone -like "*stayed*" }).Count) "Cleansing Tint: tints used $($i.Count), taken off: $(@($off | ForEach-Object { "$(& $who $_.data.hero) $("$($_.data.gone)" -replace 'BP_BattleBuff_|_C', '')" }) -join ', ')"
            $d = @(& $get "pi_damage"); $t = @($d | Where-Object { $_.data.why -like "*teamwork*" }); $k = @($d | Where-Object { $_.data.why -like "*counter*" })
            & $say (@($t | Where-Object { $_.data.why -like "*teamwork 3/3*" }).Count -and @($t | Where-Object { $_.data.why -match "teamwork [12]/3" }).Count) "Teamwork: $($t.Count) hits, $(@($t | Group-Object { "$($_.data.why)" -replace 'counter ?', '' } | ForEach-Object { "$($_.Name.Trim()): $($_.Count)" }) -join ', ')"
            $b = @(& $get "pi_death_bomb"); $g = @(& $get "hs_powerful" | Where-Object { $_.turn -in @($b | ForEach-Object { $_.turn }) }); & $say ($b -and $g.Count -ge 2 -and (& $good $g)) "Death Bomb: came on $($b.Count) times, Powerful for $(@($g | ForEach-Object { & $who $_.data.ally }) -join ', ')$(& $why $g)"
            & $say ($k) "Perilous Parry: counterattacks doubled $($k.Count) times$(if ($k) { ", times $(@($k | ForEach-Object { [math]::Round($_.data.times, 2) } | Sort-Object -Unique) -join ', ') with Teamwork" })"
            & $perilous
        }
    }
}

# The co-op effects of the starting skills. One that never came on leaves no line of its own, so each one is looked for.
function Show-HeroSkills($ev, $turns, $def, $only) {
    if ($only -eq "ap") { Show-Ap $ev; return }
    if ($only -eq "new") { Show-New $ev $turns; return }
    if ($only -eq "solo") { Show-Solo $ev $turns $def; return }
    if ($plan) { Show-Plan $ev $turns $def $only $plan; return }
    if ($only -and $only -ne "skills") { Show-Mayhem $ev $turns $def $only; return }
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $name = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Gustave"; 3 = "Sciel" }
    $texts = @(& $ev '"ev":"skill_text"' | Where-Object { $_.data.on -and $_.data.text -like "*.Description" } | ForEach-Object { $_.data.text } | Select-Object -Unique)
    & $say ($texts.Count -ge 7) "New descriptions: $($texts.Count) of 10 skills (Ice Lance only when Lune has it on)"
    $sh = @(& $ev '"ev":"hs_shield"')
    $wrong = @($sh | Where-Object { -not $_.data.ok -or $_.data.after -ne $_.data.before + 1 })
    & $say ($sh.Count -and -not $wrong) "Lumiere Assault: $($sh.Count) crits gave a shield, $($wrong.Count) wrong ($(@($sh | Where-Object { $_.data.ally } | Group-Object { $_.data.ally } | ForEach-Object { "$($_.Name.Split('_')[1]) $($_.Count)" }) -join ', '))"
    $over = @($skillActs | Where-Object { $_.skill -eq "UnleashCharge" }).Count   # left out since build 75: already checked, and a Break Stuns the target before Lune can
    $gift = @(& $ev '"ev":"hs_break_gift"')
    if ($over) { Write-Host "   Overcharge broke an enemy $(@(& $ev '"ev":"hs_break"').Count) times" }
    foreach ($h in $(if ($over) { "Lune", "Maelle", "Sciel" })) {
        $m = @($gift | Where-Object { $_.data.hero -eq $h }); $bad = @($m | Where-Object { -not $_.data.ok })
        & $say ($m.Count -and -not $bad) "   $h got their gift $($m.Count - $bad.Count) of $($m.Count) times$(if ($bad) { ': ' + ($bad[0].data | ConvertTo-Json -Compress) })"
    }
    $ice = @($skillActs | Where-Object { $_.skill -eq "IceGust" }).Count
    foreach ($s in "Immolation", "IceGust", "HealingLight", "Earthquake", "ThermalTransfer", "Thunderfall", $(if ($only) { "Electrify" } else { "Mayhem" })) {
        if ($s -eq "IceGust" -and -not $ice) { continue }
        $m = @(& $ev '"ev":"hs_stains"' | Where-Object { $_.data.skill -eq $s }); $on = @($m | Where-Object { $_.data.effect })
        & $say ($on.Count) "${s}: used $($m.Count) times, spent the right stain $($on.Count) times"
    }
    $regen = @(& $ev '"ev":"hs_regen"'); $heals = @(& $ev '"ev":"hs_regen_heal"')
    $bad = @($regen | Where-Object { -not $_.data.ok })
    & $say ($regen.Count -and -not $bad) "Healing Light: Regen given $($regen.Count) times, $($bad.Count) failed$(if ($bad) { ' (' + $bad[0].data.err + ')' })$(if ($regen) { ', to ' + (@($regen | ForEach-Object { "$($_.data.unit)".Split('_')[1] }) -join ' ') })"
    # The heal of the skill itself comes on another turn than Regen's own ones, or with a hero who already has it.
    $own = @($heals | Where-Object { $h = $_; -not @($regen | Where-Object { $_.turn -eq $h.turn }) })
    & $say (@($own | Where-Object { $_.data.amount -gt 0 }).Count) "   Regen healed $($own.Count) times$(if ($own) { ': ' + (@($own | ForEach-Object { "turn $($_.turn) $([math]::Round($_.data.amount)) of $([math]::Round($_.data.max)) HP" }) -join ', ') })"
    $crit = @(& $ev '"ev":"hs_crit"')
    $off = @($crit | Where-Object { [math]::Abs([math]::Abs([double]$_.data.beat - [double]$_.data.beat_before) - 25) -gt 0.01 })
    & $say ($crit.Count -and -not $off) "Immolation: +25% critical chance on $($crit.Count) hits, $($off.Count) with another value ($(@($crit | Group-Object { "$($_.data.by)".Split('_')[1].Replace('Noah', 'Gustave') } | ForEach-Object { "$($_.Name) $($_.Count)" }) -join ', '))"
    $shell = @(& $ev '"ev":"hs_shell"'); $bad = @($shell | Where-Object { -not $_.data.ok })
    & $say ($shell.Count -and -not $bad) "Earth Rising: Shell given $($shell.Count) times, $($bad.Count) failed$(if ($bad) { ' (' + ($bad[0].data | ConvertTo-Json -Compress) + ')' })$(if ($shell) { ', to ' + (@($shell | ForEach-Object { "$("$($_.data.ally)".Split('_')[1].Replace('Noah', 'Gustave')) for $($_.data.after) turns" }) -join ', ') })"
    $ap = @(& $ev '"ev":"hs_ap"')
    $wrong = @($ap | Where-Object {
        $b = @("$($_.data.before)".Split(" ")); $a = @("$($_.data.after)".Split(" ")); $no = $false
        for ($i = 0; $i -lt $b.Count; $i++) { $x = [int]$b[$i].Split(":")[1]; if ([int]$a[$i].Split(":")[1] -ne [math]::Min($x + 1, 9)) { $no = $true } }
        $no })
    & $say ($ap.Count -and -not $wrong) "$(if ($only) { 'Thunderfall and Electrify' } else { 'Thunderfall' }): $($ap.Count) crits (turns $(@($ap | ForEach-Object { $_.turn } | Sort-Object -Unique) -join ', ')) gave everybody 1 AP, $($wrong.Count) wrong$(if ($ap) { " (spot:AP before $($ap[0].data.before), after the last $($ap[-1].data.after))" })"
    $burn = @(& $ev '"ev":"hs_burn"'); $bad = @($burn | Where-Object { -not $_.data.ok -or $_.data.before -le 0 })
    & $say ($burn.Count -and -not $bad) "Thermal Transfer: Burn doubled $($burn.Count) times, $($bad.Count) wrong$(if ($burn) { ' (' + (@($burn | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ') + ')' })"
    if (-not $only) { Show-Mayhem $ev $turns $def "" }
    if (-not $ice) { return }
    $pick = @(& $ev '"ev":"hs_target"')
    $taunt = @(& $ev '"ev":"hs_taunt"')
    & $say ($pick.Count) "Ice Lance: $(@($taunt | Where-Object { $_.data.on }).Count) taunts, $($pick.Count) enemy choices went through it, $(@($pick | Where-Object { $_.data.wanted -ne $_.data.now }).Count) of them wanted another hero"
    $on = $false; $left = @(); $good = 0
    foreach ($t in $turns) {
        # A taunt starts during Lune's turn and ends at the start of her next one: enemy turns in between are the taunted ones.
        foreach ($x in @($taunt | Where-Object { $_.turn -le $t.turn } | Select-Object -Last 1)) { $on = [bool]$x.data.on }
        $spots = @($def | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { [int]$_.data.spot } | Sort-Object -Unique)
        if (-not $on -or $t.data.player -or $spots.Count -ne 1) { continue }
        if ($spots[0] -in 1, 2) { $good++ } else { $left += "turn $($t.turn) $($t.data.actor) hit $($name[$spots[0]])" }
    }
    $tags = @(& $ev '"ev":"hs_tag"' | Where-Object { $_.data.on }); $waits = @(& $ev '"ev":"hs_tag_waits"')
    & $say ($tags.Count -ge @($taunt | Where-Object { $_.data.on }).Count) "   TAUNT tag shown $($tags.Count) times (spot $(@($tags | ForEach-Object { $_.data.spot }) -join ' ')), had to wait for the portraits $($waits.Count) times"
    & $say ($good -and -not $left) "   attacks on one hero while the taunt was on: $good on a hero of the host, $($left.Count) on Lune or Sciel$(if ($left) { ' (' + ($left -join ', ') + ')' })"
}

Stop-Peer
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-four")
if ($Reuse) {
    $Reuse = $Reuse.TrimEnd("\")
    if (-not (Test-Path (Join-Path $Reuse "host\recording.jsonl"))) { Write-Host "STOP: no finished host launch in $Reuse"; exit 1 }
    $batch = $Reuse
}
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }   # what the window said, for the zip
$peer = $null
$planned = @{}; $ended = @{}; $doneAt = @{}
$fight = @{}   # launch -> turn -> what happened
$party = @("Frey", "Lune", "Maelle", "Sciel")
# One plan per enemy turn. Sciel is the target on every second one, so she goes through all five too.
$defPlan = @(@("dodge"), @("parry"), @("parry"), @("dodge", "parry"), @("fail"))
$class = @{ Frey = "Noah"; Lune = "Lune"; Maelle = "Maelle"; Sciel = "Sciel" }   # fakepeer.exe knows the class, not the name
$pictos = [ordered]@{}
if ($Gauntlet) {
    if (-not $PSBoundParameters.ContainsKey("MaxTurns")) { $MaxTurns = 48 }
    if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 1200 }
    if (-not $PSBoundParameters.ContainsKey("PictureEvery")) { $PictureEvery = 4 }
    # The sets of coop-fight.ps1 -Weak -Full. Not on Sciel: Lune's own ones (stains) and Survive1HP, which would keep her from dying.
    $pictos.Frey = "1stAttackBoost,25PercentMoreDamageOnBurnEnemies,AegisOnRes,AlternatingCritical,AP+1TurnStart,APDiscount,APOnBurn,APOnPowerful,APOnRush,ApplyShieldOnDamageReceived,APx2,AutoAPowerful,AutoDispelEnergy,BaseShield,BeneficialContamination,BreakShot,BurnDurationIncrease,BurningMark,Cheater,ComboAttackC,ConfidentFighter,CriticalMoment,DefenslessStrike,DispelOnAPConsume,DoubleBurn,DoubleMark,DoubleThird,FasterThanStrong,Feint,FirstLife,FreeAimBurnShot,FreeAimDamage+25,FreeAimEnergy,FreeAimMarkingShot,FreeAimPowerful,FreeAimShell,FreeAimSpeed,Frenzy,GlassCanon,GradientBreak,GradientMark,GradientOnBuff,GradientOnBurn,GradientOnCrit,GradientOnStun,GradientOvercharge,GradientStacker,GRadientTint,GradientWeakness,greaterDefenseless,greaterPowerful,greaterShell,greaterSlow,greaterSpeed,Immaculate,InflictMarkIfLess4Ap,InitialApA,InitialApB,InitialApD,Initiative,InMediasRes,LastStand,LastStandCritical,LongerShell,Overpowered,PowerDodgeCombo,PowerfulMark,PowerfulOnShell,PowerfulShield,ReviveOnce,ReviveParadox,rewardingMark,Roulette,RushOnPowerful,ShieldingDeath,SlowingAttack,Sniper,SoloFighter,SosRush,SosShell,Stand,StayMarked,StunBoost,Teamwork,TriggerHappy,Versatile,Warming".Split(",")
    $pictos.Lune = "25PercentMoreDamagewhenCharacterInverted,AegisOnRes,AlternatingCritical,AP+1TurnStart,ApplyShieldOnDamageReceived,APx2,AutoShell,BaseAttackToDarkStain,BaseShield,BurningDeath,Cheater,CleasLife,ConfidentFighter,Dodger,DoubleThird,Feint,FirstLife,Frenzy,GlassCanon,GradientOvercharge,greaterPowerful,greaterShell,IDontNeedShield,Immaculate,InitialApA,InitialApB,Initiative,LastStand,LongerShell,NoOverchargeSkillBuff,Overpowered,PowerDodgeCombo,PowerfulOnShell,PowerfulShield,ProtectiveDeath,ReviveCheer,ReviveOnce,ReviveWithPower,Roulette,Shortcut,SosPower,SosShell,Stains_ConsumeFourDarkStainsDMG+OnSkills,Survive1HP,Tainted,Teamwork,Warming".Split(",")
    $pictos.Maelle = $pictos.Frey
    $pictos.Sciel = @($pictos.Lune | Where-Object { $_ -notmatch "Stain|Survive1HP" })
    $defPlan = @(@("dodge", "parry"), @("parry"), @("parry"), @("parry", "fail", "dodge"), @("dodge"), @("parry"), @("dodge"), @("parry"))
    $low = @($LowPlan.Split(",") | ForEach-Object { $p = "$_".Split(":"); if ($p[0] -eq "-") { @{ hero = ""; pct = 100 } } else { @{ hero = $p[0]; pct = [double]$p[1] } } })
    if (-not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "host,client,group-host,group-client" }
    $moveList = @($Moves.Split(",") | ForEach-Object { $a, $b = $_.Split(":"); @{ Frey = $a; Maelle = $a; Lune = $b; Sciel = $b } })
    # One or two shots at weak points (1 AP each), then a skill if the turn started with enough AP for both, else a shot or a basic attack.
    $good = @("perfect", "success"); $mixed = @("success", "fail", "perfect")
    $one = @{ type = "freeaim"; ap = 1; shots = 1; target = "enemy:0"; parts = $true; then = @{ type = "attack" }; "else" = @{ type = "attack" } }
    $poor = $one.Clone(); $poor.ap = 2; $poor.shots = 2; $poor["else"] = $one
    $acts = @(@("Frey", 2, "Combo1_Gustave", 3, $good), @("Frey", 1, "UnleashCharge", 4, $good), @("Frey", 1, "Combo1_Gustave", 3, $mixed),
              @("Lune", 2, "Immolation", 2, $good), @("Lune", 1, "IceGust", 4, $good), @("Lune", 1, "Immolation", 2, $mixed), @("Lune", 2, "IceGust", 4, $mixed),
              @("Maelle", 1, "Spark", 3, $good), @("Maelle", 1, "Percee", 5, $mixed), @("Maelle", 2, "OffensiveSwitch", 1, $good), @("Maelle", 1, "Percee", 5, $good),
              @("Sciel", 1, "Grimprediction", 2, $good), @("Sciel", 2, "Foretelling2", 2, $mixed), @("Sciel", 1, "Foretelling2", 2, $good), @("Sciel", 2, "Grimprediction", 2, $mixed) | ForEach-Object {
        @{ hero = $_[0]; type = "freeaim"; ap = $_[1] + $_[3]; shots = $_[1]; target = "enemy:0"; parts = $true; then = @{ type = "skill"; skill = $_[2]; combo = $_[4] }; "else" = $poor } })
}
if ($HeroSkills) {
    if (-not $PSBoundParameters.ContainsKey("MaxTurns")) { $MaxTurns = 73 }; if (-not $AllSkills -and -not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 800 }
    # Six of Lune's skills, one after the other, Mayhem five times: with four Ice, Fire, Lightning, Earth and Light Stains (Gustave falls just before the last). Thermal Transfer and Mayhem with Ice give Lune a second turn at once. Immolation spends an Ice Stain, and Gustave's next turns fall on the burning enemy.
    # lune_stains below: what she gets at the start of each of her turns, so that every skill has the stain it needs.
    $skillActs = @(@("Frey", "Combo1_Gustave"), @("Frey", "Combo1_Gustave"), @("Lune", "HealingLight", "hero:Maelle"), @("Lune", "Earthquake"), @("Lune", "Immolation"), @("Lune", "ThermalTransfer"), @("Lune", "Thunderfall"), @("Lune", "Mayhem"), @("Lune", "Mayhem"), @("Lune", "Mayhem"), @("Lune", "Mayhem"), @("Lune", "Mayhem"),
                   @("Maelle", "Percee"), @("Maelle", "Spark"), @("Sciel", "Foretelling2"), @("Sciel", "Grimprediction") | ForEach-Object {
        $a = @{ hero = $_[0]; type = "skill"; skill = $_[1]; combo = @("perfect", "success") }
        if ($_.Count -gt 2) { $a.target = $_[2] }
        $a })
}
if ($Balance -and -not $PSBoundParameters.ContainsKey("Stages")) { $Stages = "host,client,boss-host,boss-client" }
function Read-Status([string]$text) {
    @($text.Split(",") | Where-Object { $_ } | ForEach-Object {
        $p = $_.Split(":")
        if ($p[3] -eq "remove") { @{ turn = [int]$p[0]; unit = $p[1]; buff = $p[2]; do = "remove"; wait = $true } }
        else { @{ turn = [int]$p[0]; unit = $p[1]; buff = $p[2]; stacks = [int]$p[3]; turns = [int]$p[4]; source = "$($p[5])"; do = $(if ($p.Count -gt 6) { $p[6] } else { "add" }); wait = $true } }
    })
}
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in $Stages.Split(",")) {
        $dir = Join-Path $batch $stage
        $isHost = $stage -like "*host"
        $group = $stage -like "group*"
        $boss = $stage -like "boss*"
        $hostDir = Join-Path $batch ($stage -replace "client$", "host")
        $rec = Join-Path $hostDir "recording.jsonl"
        # Short launches of -HeroSkills, on the host's side only: Lune's first skill is Mayhem with four Stains of one kind, or ("skills") the other new skills one after another.
        $only = $(if ($HeroSkills -and $stage -match '^(fire|ice|lightning|earth|light|skills|ap|new|solo|maelle1|maelle2|sciel1|sciel2|skills1|skills2|pictos|rest|twilight)-(host|client)$') { $Matches[1] } else { "" })
        $plan = $(if ($only -match '^(maelle|sciel|skills\d|pictos|rest|twilight)') { Get-Plan $only })
        $limit = $(if ($plan) { $plan.limit } elseif ($group) { $GroupTurns } elseif ($only -eq "skills") { 42 } elseif ($only -eq "ap") { 36 } elseif ($only -eq "new") { 34 } elseif ($only -eq "solo") { 50 } elseif ($only -eq "fire") { 16 } elseif ($only) { 11 } else { $MaxTurns })
        $useActs = $skillActs
        if ($plan) { $useActs = $plan.acts }
        elseif ($only -eq "skills") { $useActs = @($skillActs | Where-Object { $_.skill -ne "Mayhem" }) + @(@{ hero = "Lune"; type = "skill"; skill = "Electrify"; combo = @("perfect", "success") }) }
        elseif ($only -eq "ap") { $useActs = @($skillActs | Where-Object { $_.hero -ne "Lune" -and $_.skill -ne "UnleashCharge" }) + @("Immolation", "ThermalTransfer", "Thunderfall", "Mayhem", "ThermalTransfer", "Electrify" | ForEach-Object { @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") } }) }
        elseif ($only -eq "new") {   # Maelle hits the second enemy, so that Wildfire's critical chance shows on more than one
            $useActs = @($skillActs | Where-Object { $_.hero -ne "Lune" -and $_.skill -ne "UnleashCharge" } | ForEach-Object { $a = @{} + $_; if ($a.hero -eq "Maelle") { $a.target = "enemy:1" }; $a }) +
                       @("Wildfire", "RockSlide", "Rebirth" | ForEach-Object { $a = @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") }; if ($_ -eq "Rebirth") { $a.target = "hero:Frey" }; $a })
        }
        elseif ($only -eq "solo") {   # without F7 and without another player: one boss, Gustave's six later skills, Lune's two starting ones
            $useActs = @($skillActs | Where-Object { $_.hero -notin "Lune", "Frey" }) + @("Immolation", "IceGust", "Immolation", "Immolation", "IceGust", "IceGust" | ForEach-Object { @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") } }) +
                       @((Plan-Skill "Frey" "MarkingShot_Gustave"), (Plan-Skill "Frey" "PerfectRecovery_Gustave" "self"), (Plan-Skill "Frey" "FromFire_Gustave"), (Plan-Skill "Frey" "StrikeStorm_Gustave"), (Plan-Skill "Frey" "PerfectBreak_Gustave"), (Plan-Skill "Frey" "Powerful_Gustave" "hero:Lune"))   # Powerful last: its taunt brings the boss onto Gustave
        }
        elseif ($only) { $useActs = @($skillActs | Where-Object { $_.hero -ne "Lune" -and $_.skill -ne "UnleashCharge" }) + @("Mayhem", "Immolation" | ForEach-Object { @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") } }) }
        $old = $Reuse -and $isHost -and (Test-Path $rec)   # already played: only read again, for the comparison
        if (-not $old -and (Test-Path $dir)) { Remove-Item $dir -Recurse -Force }
        New-Item -ItemType Directory -Force $dir | Out-Null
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
        if ($Gauntlet) {
            $sc.moves = $moveList; $sc.moves_next = @("Lune", "Sciel"); $sc.moves_from = "Portier"
            $sc.unlock_jump = $true   # not learned yet in this save: every jump would be refused
        }
        if ($group) {
            $sc.encounter = $GroupEncounter; $sc.moves_from = "Renoir"; $sc.break_after = 99; $sc.Remove("target_hero")
            $sc.actions = @(@{ type = "attack"; target = 0 }, @{ type = "skip" })
        } elseif ($Gauntlet) {
            $sc.immortal_heroes = $false; $sc.Remove("hero_hp"); $sc.enemy_hp_x = 10000; $sc.break_after = 3
            $sc.actions = $acts; $sc.hero_low = $low; $sc.target_hero = "low"
            $sc.statuses = @(Read-Status $(if ($isHost) { $Statuses } else { "$Statuses,$BrokenStatuses" }))
            if ($isHost) { $sc.pictos = $pictos } else { $sc.part_flip = $PartFlip }
        }
        if ($HeroSkills -and -not $boss) { $sc.Remove("target_hero"); $sc.actions = $useActs; $sc.hero_ap = 5; if (@($useActs | Where-Object { $_.skill -eq "UnleashCharge" })) { $sc.fill_break = "Frey" }; $sc.sure_crits = @("Thunderfall", "Mayhem")
            $sc.hero_hp = 130   # of 160: room to heal, and enough for any single hit
            $sc.unequip = @(@{ hero = "Lune"; skill = "/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_IceGust.DA_Skill_Lune_IceGust" })   # six places, and Ice Lance is already checked
            $sc.learn = @("HealingLight", "EarthQuake", "Thunderfall", "Mayhem", "ThermalTransfer" | ForEach-Object { @{ hero = "Lune"; skill = "/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_$_.DA_Skill_Lune_$_" } }); $sc.lune_stains = @(@(5, 5), @(4), @(3), @(5, 5), @(2), @(3, 3, 3, 3), @(2, 2, 2, 2), @(4, 4, 4, 4), @(5, 5, 5, 5), @(7, 7, 7, 7)); $sc.light_down = "Frey" }
        if ($only) {
            $asset = { param($n) @{ hero = "Lune"; skill = "/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_$n.DA_Skill_Lune_$n" } }
            if ($plan) {
                foreach ($k in "light_down", "fill_break", "unequip", "learn", "lune_stains", "defense_turns") { $sc.Remove($k) }
                $sc.hero_ap = $plan.ap; $sc.sure_crits = @($(if ($plan.crits) { $plan.crits } else { "None" })); $sc.break_after = 99   # an enemy breaks only where the plan says so
                foreach ($k in "learn", "unequip", "prep", "done", "pictos", "items", "lune_stains", "light_down") { if ($plan[$k]) { $sc[$k] = $plan[$k] } }
                if ($TwoSides -and $isHost) { $sc.done_extra = 6 }
                if (-not $isHost) {
                    # The pictos must come from the mod. Lune and Sciel do here what the stand-in player did on the host's side; Gustave's and Maelle's defenses come from the recording.
                    $sc.Remove("pictos"); $sc.defense_turns = @(, @($(if ($plan.fake) { $plan.fake } else { "dodge" })))
                    $bare = { param($t) $c = @{} + $t; $c.Remove("defend"); $c }; $sc.prep = @{}
                    foreach ($h in $plan.prep.Keys) { $sc.prep[$h] = $(if ($h -eq "start") { & $bare $plan.prep[$h] } else { , @($plan.prep[$h] | ForEach-Object { $e = @{} + $_; if ($null -ne $e.then) { $e.then = & $bare $e.then }; $e }) }) }
                    if ($plan.spoil) { $sc.spoil = $plan.spoil }
                }
            } elseif ($only -eq "skills") {
                $sc.sure_crits = @("Thunderfall", "Electrify"); $sc.Remove("light_down")
                $sc.learn = @("HealingLight", "EarthQuake", "Thunderfall", "Electrify", "ThermalTransfer" | ForEach-Object { & $asset $_ })
                $sc.lune_stains = @(@(5, 5), @(4), @(3), @(5, 5), @(2), @(2))
            } elseif ($only -eq "ap") {   # Thunderfall and Electrify, and Thermal Transfer on a little Burn and on Mayhem's 100
                $sc.sure_crits = @("Thunderfall", "Electrify"); $sc.Remove("light_down"); $sc.Remove("fill_break")
                $sc.learn = @("Thunderfall", "Electrify", "ThermalTransfer", "Mayhem" | ForEach-Object { & $asset $_ })
                $sc.lune_stains = @(@(3), @(5, 5), @(2), @(2, 2, 2, 2), @(5, 5), @(2))
            } elseif ($only -eq "new") {   # Wildfire, Rockslide, and Rebirth on Gustave, who falls at the start of that turn (light_down)
                $sc.sure_crits = @("None"); $sc.Remove("fill_break")
                $sc.learn = @("Wildfire", "EarthSpike", "Rebirth" | ForEach-Object { & $asset $_ })
                $sc.lune_stains = @(@(3, 3), @(4, 3, 2), @(4, 4, 4))
            } elseif ($only -eq "solo") {
                $sc.encounter = "SM_Eveque*1"; $sc.unlock_jump = $true
                $sc.hero_ap = 8   # Strike Storm costs 7, and 9 is full: room to see 1 AP more
                $sc.sure_crits = @("StrikeStorm_Gustave"); $sc.Remove("light_down"); $sc.fill_break = "Frey"   # of these skills only Shatter can Break
                $gus = { param($n) @{ hero = "Frey"; skill = "/Game/Gameplay/SkillTree/Content/Gustave/DA_Skill_Gustave_$n.DA_Skill_Gustave_$n" } }
                $sc.unequip = @("Combo1", "UnleashCharge" | ForEach-Object { & $gus $_ })   # six places
                $sc.learn = @("Powerful", "MarkingShot", "PerfectRecovery", "FromFire", "Strikestorm", "PerfectBreak" | ForEach-Object { & $gus $_ })
                $sc.lune_stains = @(@(3), @(5), @(3), @(3), @(5), @(5))
            } else {
                $n = @{ fire = 2; ice = 3; lightning = 4; earth = 5; light = 7 }[$only]
                $sc.sure_crits = @($(if ($only -eq "lightning") { "Mayhem" } else { "None" })); $sc.learn = @(& $asset "Mayhem"); $sc.Remove("unequip"); $sc.Remove("fill_break")   # no Overcharge: a Break would Stun the target before Mayhem does
                $sc.lune_stains = @(, @($n, $n, $n, $n))
                if ($only -ne "light") { $sc.Remove("light_down") }
            }
        }
        if ($boss) { $sc.encounter = @($GroupEncounter.Split(","))[$(if ($stage -match "^boss(\d)") { [int]$Matches[1] - 1 } else { 0 })]; $sc.Remove("target_hero"); $sc.unlock_jump = $true }
        if ($boss -and $BossHP) { $sc.enemy_hp = @($BossHP.Split(",") | ForEach-Object { $p = $_.Split(":"); @{ enemy = $p[0]; turn = [int]$p[1]; pct = [double]$p[2] } }) }
        $defNow = $defPlan
        if ($boss -and $BossDefenses) { $defNow = @($BossDefenses.Split(",") | ForEach-Object { ,@($_.Trim().Split(" ")) }); $sc.defense_turns = $defNow }
        if ($isHost) {
            # The host goes further than the joining player, so that the recording never ends first.
            $sc.max_turns = $limit + $(if ($TwoSides) { 10 } else { 3 }); $sc.wait_players = 1
            $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off")
            if ($only -eq "solo") { $sc.wait_players = 0; $sc.launch_args = @("-e33solo=1", "-e33seed=$Seed", "-e33updates=off") }
            $script = Join-Path $dir "fakeclient.json"
            $fake = [ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
                actions = @(@{ type = "attack" }); defense_turns = $defNow }
            # fakepeer.exe finds a hero by the class, and Gustave's is Noah. With "Frey" it would aim at the first enemy (build 84: Rebirth on the Portier).
            if ($HeroSkills -and -not $boss) { $fake.actions = @($useActs | Where-Object { $_.hero -in "Lune", "Sciel" } | ForEach-Object { $a = @{} + $_; if ($a.target) { $a.target = "$($a.target)" -replace "Frey", "Noah" }; $a }) }
            if ($plan) { $fake.defense_turns = @(, @($(if ($plan.fake) { $plan.fake } else { "dodge" }))) }
            if ($Gauntlet) {
                $fake.moves_from = $sc.moves_from; $fake.moves_next = $sc.moves_next
                $fake.moves = @($moveList | ForEach-Object { @{ Lune = $_.Lune; Sciel = $_.Sciel } })
                if ($group) { $fake.actions = @(@{ type = "attack" }, @{ type = "skip" }) }
                else {
                    $fake.actions = @($acts | Where-Object { $_.hero -in "Lune", "Sciel" })
                    $fake.hero_low = @($low | ForEach-Object { if ($_.hero) { $class[$_.hero] } else { "" } })
                }
            }
            if (-not $old) { Save-Json $script $fake }
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $rec)
        } else {
            $sc.max_turns = $limit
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
            if ($isHost -and $only -ne "solo") { $peer = Start-Process $fakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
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
        foreach ($a in @(& $ev '"ev":"tr_arena"')) { Write-Host "   arena: $(if ($a.data.own) { "the boss's own ($($a.data.own))" } else { 'the one closest to the save, not the real place of this fight' })" }
        foreach ($c in @(& $ev '"ev":"fight_camera_sum"')) { Write-Host "   enemy attack cameras: $($c.data.shots), $($c.data.blocked) with scenery in the way" }
        & $ev '"ev":"four_limit"' | ForEach-Object { Write-Host "   $(if ($_.data.found -eq 2) { 'OK ' } else { 'BAD' }) limit of three found and raised: $($_.data.what)" }
        $fightRules = @(& $ev '"ev":"balance_fight"') | Select-Object -First 1
        if ($fightRules) { Write-Host "   $(if ($fightRules.data.on -and ($isHost -or $fightRules.data.from -eq 'host')) { 'OK ' } else { 'BAD' }) stronger enemies for $($fightRules.data.heroes) heroes: $($fightRules.data.on), numbers from: $(if ($isHost) { 'this game' } else { $fightRules.data.from })" }
        else { Write-Host "   BAD no sign of the stronger enemies" }
        foreach ($b in @(& $ev '"ev":"balance_enemy"')) { $x = $b.data; Write-Host "   $(if ($x.changed) { 'OK ' } else { 'BAD' }) $($x.enemy) ($($x.kind)): HP $($x.hp_game) to $($x.hp), speed $($x.speed_game) to $($x.speed), attack $($x.attack_game) to $($x.attack)" }
        foreach ($b in @(& $ev '"ev":"balance_extra"')) { Write-Host "   $(if ($b.data.added) { 'OK ' } else { 'BAD' }) extra enemy: $($b.data.enemy) at place $($b.data.spot)" }
        if ($Balance -and -not @(& $ev '"ev":"balance_extra"')) { Write-Host "   $(if ($sc.encounter -match 'Goblu|Petank_Orange') { 'OK  no extra enemy here, as planned' } else { 'BAD no extra enemy in this fight' })" }
        foreach ($b in @(& $ev '"ev":"balance_place"')) { Write-Host "   place of the extra enemy: $(if ($b.data.well) { 'the one of the arena' } else { 'moved next to the first enemy' })" }
        & $ev '"ev":"balance_error"' | ForEach-Object { Write-Host "   BAD $($_.data.enemy): $($_.data.what)" }
        # Hits of a grey-screen attack: only a gradient counter stops them, and this save hasn't learned it. The stand-in player can't tell and says "parried".
        $grey = @(& $ev '"ev":"tr_gradient_hit"' | ForEach-Object { "$($_.turn):$($_.data.spot):$($_.data.hit)" })
        $n = @{}; foreach ($g in $grey) { $k = [int]$g.Split(":")[0]; if (-not $isHost -or $g.Split(":")[1] -in "0", "3") { $n[$k]++ } }
        $refused = @(& $ev '"ev":"coop_defense_verdict_mismatch"' | Where-Object { $k = [int]$_.turn; if ($n[$k] -gt 0) { $n[$k]--; $false } else { $true } })
        Write-Host "   $(if ($refused) { 'BAD' } else { 'OK ' }) dodges and parries of the other player that did not count here: $($refused.Count)$(if ($refused) { ' (turn ' + (@($refused | ForEach-Object { $_.turn }) -join ', ') + ')' })"
        $turns = @(& $ev '"ev":"tr_turn"')
        $in = @(); if ($turns) { $in = @($turns[0].data.state.players) }
        Write-Host "   $(if ($in.Count -eq 4) { 'OK ' } else { 'BAD' }) $($in.Count) of 4 heroes in the fight, $($turns.Count) turns"
        if ($Balance -and $turns) { $foes = @($turns[0].data.state.enemies); Write-Host "   $($foes.Count) enemies in the fight: $(($foes | ForEach-Object { $_.name }) -join ', ')"; foreach ($f in $foes) { Write-Host "   $($f.name): $(@($turns | Where-Object { $_.data.actor -eq $f.name }).Count) turns" } }
        # Who joined the fight later, and a boss's phases.
        if ($Balance -and $turns) {
            $seen = @($turns[0].data.state.enemies | ForEach-Object { "$($_.name):$($_.spot)" })
            foreach ($t in $turns) { foreach ($f in @($t.data.state.enemies)) { if ($seen -notcontains "$($f.name):$($f.spot)") { $seen += "$($f.name):$($f.spot)"; Write-Host "   joined the fight, turn $($t.turn): $($f.name) at place $($f.spot)" } } }
            $phase = ""
            foreach ($e in @(& $ev '"ev":"coop_enemy_state".*"CurrentPhase"')) {
                $m = [regex]::Matches(($e | ConvertTo-Json -Depth 12 -Compress), '"(CurrentPhase|EnterPhase2|EnterPhase3|AlreadySummoned|AlliesAlive)":\s*(-?[0-9]+)')
                $now = @($m | ForEach-Object { "$($_.Groups[1].Value) $($_.Groups[2].Value)" }) -join ", "
                if ($now -ne $phase) { $phase = $now; Write-Host "   boss phase, turn $($e.turn): $now" }
            }
        }
        foreach ($b in @(& $ev '"ev":"balance_summon"')) { Write-Host "   $(if ($b.data.got -ge 0) { 'OK ' } else { 'BAD' }) called in: $($b.data.enemy) wanted place $($b.data.asked), got $($b.data.got)" }
        # A boss whose own skills do more: what came up, and whether it was done.
        $skill = @(& $ev '"ev":"skill_hit"')
        foreach ($g in @($skill | Group-Object { $_.data.skill })) {
            $on = @($g.Group | Where-Object { $_.data.hit -and -not $_.data.parried -and -not $_.data.dodged })
            Write-Host "   $(if ($g.Name -eq 'unknown') { 'BAD' } else { 'OK ' }) $($g.Name): $($g.Count) hits, $($on.Count) landed, damage $(@($on | ForEach-Object { [math]::Round([double]$_.data.damage) } | Sort-Object -Unique) -join ', ')"
        }
        foreach ($g in @(& $ev '"ev":"skill_status"' | Group-Object { "$($_.data.why): $($_.data.buff) on $($_.data.unit), done: $($_.data.ok)" })) { Write-Host "   $(if ($g.Name -match 'True$') { 'OK ' } else { 'BAD' }) $($g.Name), $($g.Count) times" }
        $taken = @(& $ev '"ev":"skill_ap"')
        if ($taken) { $wrong = @($taken | Where-Object { $_.data.after -ne $_.data.before - 1 }); Write-Host "   $(if ($wrong) { 'BAD' } else { 'OK ' }) AP taken by punches: $($taken.Count) times, $($wrong.Count) wrong" }
        foreach ($k in @(& $ev '"ev":"skill_shield"')) { Write-Host "   OK  shields from flowers, turn $($k.turn): $($k.data.game) in the game, now $($k.data.now)" }
        if ($boss -and $sc.encounter -match "Goblu") {
            # An effect that never came on leaves no line of its own, so each one is looked for.
            $given = { param($why) @(& $ev '"ev":"skill_status"' | Where-Object { $_.data.why -eq $why -and $_.data.ok }).Count }
            $effects = [ordered]@{ "Defenseless after the jumps" = (& $given "jumps"); "AP taken by punches" = $taken.Count
                "stronger slam" = @($skill | Where-Object { $_.data.skill -eq "slam" -and $_.data.hit -and -not $_.data.parried -and -not $_.data.dodged }).Count
                "double shields from blue flowers" = @(& $ev '"ev":"skill_shield"').Count; "Powerful from red flowers" = (& $given "red flower"); "faster at low health" = (& $given "low health") }
            foreach ($k in $effects.Keys) { Write-Host "   $(if ($effects[$k]) { 'OK ' } else { 'BAD' }) Goblu, ${k}: $($effects[$k]) times" }
        }
        if ($boss -and $sc.encounter -match "Petank") {
            $by = @(& $ev '"ev":"skill_helper_hit"'); $on = @($by | Where-Object { $_.data.landed })
            Write-Host "   hits by the Petank's helpers: $($by.Count), landed: $($on.Count) ($(($by | ForEach-Object { $_.data.by } | Sort-Object -Unique) -join ', '))"
            $weak = @(& $ev '"ev":"skill_status"' | Where-Object { $_.data.why -eq "petank helper" })
            if (-not $on.Count) { Write-Host "   none of them landed, so nobody could be weakened" } else { Write-Host "   $(if ($on.Count -and $weak.Count -eq $on.Count -and -not @($weak | Where-Object { -not $_.data.ok })) { 'OK ' } else { 'BAD' }) heroes weakened: $($weak.Count) times" }
            $last = $turns | Select-Object -Last 1
            $over = @(& $ev '"ev":"tr_battle_end"')
            Write-Host "   $(if ($over) { "the fight ended by itself in turn $($over[0].turn), result $($over[0].data.result)" } else { "the fight was still going at turn $($last.turn)" }), enemies left: $((@($last.data.state.enemies | Where-Object { -not $_.dead }) | ForEach-Object { $_.name }) -join ', ')"
        }
        $mine = @(& $ev '"ev":"tr_action"' | ForEach-Object { $_.data.actor })   # not by turn: a skipped turn is logged after the next one started
        foreach ($h in $in) {
            $all = @($turns | Where-Object { $_.data.actor -eq $h.name })
            $here = @($mine | Where-Object { $_ -eq $h.name }).Count
            $byHost = $only -eq "solo" -or $h.name -match "Noah|Maelle"
            $good = $all.Count -and $(if ($byHost -eq $isHost) { $here -ge $all.Count - 1 } else { $here -eq 0 })
            Write-Host "   $(if ($good) { 'OK ' } else { 'BAD' }) $($h.name): $($all.Count) turns, $here of them played by this game ($(if ($byHost) { 'host' } else { 'joining player' })'s hero)"
        }
        $def = @(& $ev '"ev":"coop_defense_(local|imposed)"')
        $aimed = @(& $ev '"ev":"tr_target"' | ForEach-Object { $_.turn })
        $alone = @($def | Where-Object { $_.data.spot -eq 3 -and $aimed -contains $_.turn })
        # The host goes on for a few turns after everything planned was played: those count for nothing.
        $over = @(& $ev '"ev":"tr_done"' | Select-Object -First 1); $cut = $(if ($over) { [int]$over[0].turn } else { 100000 })
        if ($over) { $doneAt[$stage] = $cut } elseif ($TwoSides) { Write-Host "   BAD this launch ended before everything planned was played" }
        $evCut = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line | ConvertFrom-Json } | Where-Object { $_.turn -lt $cut }) }
        if ($HeroSkills -and -not $boss) { if ($TwoSides) { Show-HeroSkills $evCut @($turns | Where-Object { $_.turn -le $cut }) @($def | Where-Object { $_.turn -lt $cut }) $only } else { Show-HeroSkills $ev $turns $def $only } }
        if (-not $Gauntlet -and -not $boss -and -not $Balance -and -not $HeroSkills) { Write-Host "   $(if ($alone) { 'OK ' } else { 'BAD' }) hits on Sciel alone: $(@($alone | Where-Object { $_.data.result -eq 1 }).Count) parried, $(@($alone | Where-Object { $_.data.result -ge 2 }).Count) dodged, $(@($alone | Where-Object { $_.data.result -eq 0 }).Count) taken" }
        $team = @(& $ev '"ev":"four_shot"' | Where-Object { $_.data.team_frames -gt 0 })
        $out = @($team | Where-Object { $_.data.need -gt 1.01 })
        $left = @($out | Where-Object { $_.data.need -gt $_.data.wider + 0.02 })
        Write-Host "   enemy attack cameras that show the team: $($team.Count), $($out.Count) of them left Sciel out and were opened wider, $($left.Count) still leave her out"
        foreach ($c in @(& $ev '"ev":"four_counter"')) { Write-Host "   $(if ($c.data.attached) { 'OK ' } else { 'BAD' }) group counter: $($c.data.hero) placed next to $($c.data.next_to)" }
        if (-not $group -and -not $Balance -and -not $HeroSkills -and -not (Select-String -Path $log.FullName -Pattern '"ev":"four_counter"' -Quiet)) { Write-Host "   BAD no group counter with all four seen" }
        $away = @(& $ev '"ev":"four_counter_back"')
        if ($away) { $far = @($away | Where-Object { $_.data.off -gt 100 -or $_.data.held }); Write-Host "   $(if ($far) { 'BAD' } else { 'OK ' }) after it, heroes back at their own place: $($away.Count - $far.Count) of $($away.Count)" }
        $fixes = @(& $ev '"ev":"coop_resync"')
        # Broken on purpose on this side only: seen until the start of the next turn.
        $broken = @(@(& $ev '"ev":"tr_part_flip"') + @(& $ev '"ev":"tr_spoil"') + @(& $ev '"ev":"tr_status".*"do":"(edit|remove)"') | ForEach-Object { [int]$_.turn; [int]$_.turn + 1 } | Sort-Object -Unique)
        $planned[$stage] = $broken
        $other = @($fixes | Where-Object { $broken -notcontains $_.turn })
        Write-Host "   turns the mod had to correct: $($fixes.Count)$(if ($fixes) { ' (turn ' + (@($fixes | ForEach-Object { $_.turn }) -join ', ') + ')' })$(if ($Gauntlet -or $TwoSides) { ", $($other.Count) of them not planned by the test" })"
        if ($TwoSides -and -not $isHost) {
            Write-Host "   $(if ($other) { 'BAD' } else { 'OK ' }) the check at the start of each turn found nothing to correct by itself: $($other.Count) turns"
            foreach ($f in $other) { Write-Host "      turn $($f.turn): $($f.data.diff | ConvertTo-Json -Compress -Depth 6)" }
            $spoilt = @(& $ev '"ev":"tr_spoil"')
            if ($plan.spoil) {
                $n = 1 + @($plan.spoil | ForEach-Object { if ($_.fields) { $_.fields.Keys } }).Count; $bad = @($spoilt | Where-Object { -not $_.data.ok })
                Write-Host "   $(if ($spoilt.Count -eq $n -and -not $bad) { 'OK ' } else { 'BAD' }) broken here on purpose: $($spoilt.Count) of $n things$(if ($spoilt) { " (turn $($spoilt[0].turn))" })$(if ($bad) { ', did not take: ' + (@($bad | ForEach-Object { "$($_.data.unit) $($_.data.field)" }) -join ', ') })"
                $fix = @($fixes | Where-Object { $spoilt -and $_.turn -eq $spoilt[0].turn + 1 }); $seen = "$(@($fix | ForEach-Object { $_.data.diff }) | ConvertTo-Json -Compress -Depth 6)"
                $miss = @($spoilt | Where-Object { $_.data.ok -and $seen -notlike "*$($_.data.field)*" } | ForEach-Object { "$($_.data.unit) $($_.data.field)" })
                Write-Host "   $(if ($fix -and $fix[0].data.fixed -and -not $miss) { 'OK ' } else { 'BAD' }) put right at the start of the next turn: $(if ($fix) { "$($fix[0].data.fixed)" } else { 'no correction' })$(if ($miss) { ", not noticed: $($miss -join ', ')" })"
            }
        }
        foreach ($f in $fixes) { Write-Host "      $(if ($f.data.fixed) { 'fixed    ' } else { 'NOT FIXED' }) turn $($f.turn): $((@($f.data.diff) | ForEach-Object { "$("$($_.u)".Split(':')[0]) $($_.f)" }) -join ', ')" }
        if ($Gauntlet -and -not $group) { Show-Gauntlet $stage $ev $turns $def }
        if ($Gauntlet) { Show-Group $ev $turns $def $group $grey }
        $lost = @(& $ev '"ev":"tr_enemy_heal"')
        $fight[$stage] = @{}
        $stop = @(& $ev '"ev":"tr_battle_end"' | Select-Object -First 1)
        if ($stop) { $ended[$stage] = [int]$stop[0].turn }
        # What the co-op effects did, for the comparison: numbers after each one, in order.
        $did = @{}
        if ($HeroSkills) {
            foreach ($e in @(& $ev '"ev":"(?:hs|pi)_(death_bomb|healing_mark|sos_shell|ap|ally_ap|cleanse|parry_ap|damage|foretell|foretell_used|omen|omen_damage|omen_heal|twilight|fury|intervention|parry|parry_burn|parry_lost|parry_skill|parry_damage|counter_shield|egide_heal|fleuret_shields|next_hit|spark_burn|swift_ap|mezzo|mezzo_forte|curse|payback_break|ap|full_ap|powerful|mark_ap|mark_charge|team_heal|crit_ap|shell|defenseless|rebirth|rush|regen|regen_heal|burn|mark|shield|stun|second_turn|mayhem|mayhem_added|mayhem_hits|mayhem_burn|mayhem_shield|mayhem_heal|mayhem_raised|stains|exposed|shot|omen_heal|rebirth|second_turn|death_bomb)"')) {
                $x = $e.data; $k = [int]$e.turn
                $say1 = @("spot", "unit", "ally", "hero", "enemy", "skill", "spent", "element", "kind", "critical", "of", "landed", "amount", "after", "bonus", "cards", "ok") | Where-Object { $null -ne $x.$_ } | ForEach-Object { "$(if ($x.$_ -is [double] -or $x.$_ -is [decimal]) { [math]::Round([double]$x.$_, 2) } else { $x.$_ })" -replace '^BP_(EnemyBattle_)?|_C$', '' }
                $did[$k] += @(" [$($e.ev.Substring(3)) $($say1 -join ' ')]")
            }
            foreach ($k in @($did.Keys)) { $did[$k] = @($did[$k] | Sort-Object) -join "" }   # what happens in the same moment may be written in another order on the other side
        }
        foreach ($t in $turns) {
            if ($t.turn -gt $limit) { continue }
            $d = @($def | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { $h = "$($_.data.spot):$($_.data.hit)"; "${h}:$(if ($grey -contains "$($_.turn):$h") { 'grey' } else { $_.data.result })" } | Sort-Object -Unique) -join " "
            $l = @($lost | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { "$($_.data.spot):$([math]::Round([double]$_.data.lost, 1))" } | Sort-Object -Unique) -join " "
            $h = @($t.data.state.players | Sort-Object spot | ForEach-Object { "$($_.spot):$([math]::Round([double]$_.hp, 1))/$([math]::Round([double]$_.ap, 1))/$($_.shield)" }) -join " "
            $fight[$stage][[int]$t.turn] = "$($t.data.actor) | defenses $d | enemies lost $l$(if ($Gauntlet) { " | hp/ap/shield $h" })$(if ($HeroSkills) { " | shields $(@($t.data.state.players | Sort-Object spot | ForEach-Object { "$($_.spot):$($_.shield)" }) -join ' ') | effects$($did[[int]$t.turn])" })"
        }
    }
    foreach ($pre in "", "group-", "boss-", "boss2-", "boss3-", "boss4-", "skills1-", "skills2-", "rest-", "pictos-") {
        $x = $fight["${pre}host"]; $y = $fight["${pre}client"]
        if (-not $x -or -not $y) { continue }
        $limit = $(if ($pre -eq "group-") { $GroupTurns } else { $MaxTurns }); $skip = @($planned["${pre}client"])
        if ($ended["${pre}host"] -and $ended["${pre}host"] -eq $ended["${pre}client"]) { $limit = [math]::Min($limit, $ended["${pre}host"]) }   # a Petank runs away
        $a = $doneAt["${pre}host"]; $b = $doneAt["${pre}client"]
        if ($TwoSides) { Write-Host "$(if ($a -and $a -eq $b) { 'OK ' } else { 'BAD' }) everything planned was played by turn $a on the host's side, $b on the joining side ($($pre.TrimEnd('-')))"; $limit = $(if ($a -and $b) { [math]::Min($a, $b) - 1 } else { 100000 }) }
        $both = @($x.Keys | Where-Object { $y.ContainsKey($_) -and (-not $TwoSides -or $_ -le $limit) } | Sort-Object)
        $diff = @($both | Where-Object { $x[$_] -ne $y[$_] -and $skip -notcontains $_ })
        Write-Host "$(if ($both.Count -ge $limit - 1 -and -not $diff) { 'OK ' } else { 'BAD' }) both sides compared$(if ($pre) { " ($($pre.TrimEnd('-')))" }): $($both.Count) turns, $($diff.Count) different$(if ($skip) { " (left out, broken on purpose: turn $($skip -join ', '))" })"
        foreach ($t in $diff) { Write-Host "   turn ${t}, host:   $($x[$t])"; Write-Host "   turn ${t}, client: $($y[$t])" }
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
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
