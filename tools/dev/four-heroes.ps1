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
    foreach ($s in "Powerful", "MarkingShot", "PerfectRecovery", "FromFire", "StrikeStorm", "PerfectBreak") {
        $n = @(& $ev "`"ev`":`"tr_action`".*`"${s}_Gustave`"").Count; & $say $n "      $s used $n times"
    }
    $p = @(& $ev '"ev":"hs_powerful"'); $bad = @($p | Where-Object { -not $_.data.ok })
    & $say ($p.Count -and $p.Count % 4 -eq 0 -and -not $bad) "Powerful: on all four heroes, $($p.Count) times in all, $($bad.Count) failed$(if ($bad) { ' (' + $bad[0].data.err + ')' }); the game itself had reached $(@($p | Where-Object { $_.data.before -gt 0 }).Count)"
    $t = @($taunt | Where-Object { $_.data.on -and $_.data.by -eq 2 })
    & $say ($t.Count -and -not @($t | Where-Object { $_.data.to -ne 2 }).Count) "   Gustave taunted $($t.Count) times; attacks on Gustave alone meanwhile: $self"
    $shot = @(& $ev '"ev":"hs_shot"' | Where-Object { $_.data.ok }); $ap = @(& $ev '"ev":"hs_mark_ap"'); $ch = @(& $ev '"ev":"hs_mark_charge"')
    & $say ($shot.Count -and $ap.Count -and -not @($ap | Where-Object { -not $_.data.ok -or $_.data.after -ne [math]::Min($_.data.before + 1, 9) })) "Marking Shot: Marked $($shot.Count) times, 1 AP to an ally $($ap.Count) times ($(@($ap | ForEach-Object { "$(& $who $_) $($_.data.before) to $($_.data.after)" }) -join ', '))"
    & $say ($ch.Count -and -not @($ch | Where-Object { -not $_.data.ok })) "   Gustave's Charges: $(@($ch | ForEach-Object { "$($_.data.before) to $($_.data.after)" }) -join ', ')"
    $acts = @{}; foreach ($a in @(& $ev '"ev":"tr_action".*"PerfectRecovery_Gustave"')) { $acts[[int]$a.turn] = 1 }
    $r = @(& $ev '"ev":"hs_regen"' | Where-Object { $acts[[int]$_.turn] })
    & $say ($r.Count -and -not @($r | Where-Object { -not $_.data.ok -or "$($_.data.unit)" -match "Noah" })) "Recovery: Regen to $(@($r | ForEach-Object { & $who $_ }) -join ', ')"
    $h = @(& $ev '"ev":"hs_team_heal"'); $bad = @($h | Where-Object { -not $_.data.ok })
    & $say ($h.Count -and -not $bad) "From Fire: healed $(@($h | ForEach-Object { "$(& $who $_) $([math]::Round($_.data.before)) to $([math]::Round($_.data.after))" }) -join ', ') ($(@($h | ForEach-Object { $_.data.why } | Select-Object -Unique) -join ', ')), $($bad.Count) wrong"
    $c = @(& $ev '"ev":"hs_crit_ap"')
    & $say ($c.Count -and -not @($c | Where-Object { -not $_.data.ok -or $_.data.after -ne [math]::Min($_.data.before + 1, 9) })) "Strike Storm: 1 AP on $($c.Count) critical hits ($(@($c | ForEach-Object { "$(& $who $_) $($_.data.before) to $($_.data.after)" }) -join ', '))"
    $b = @(& $ev '"ev":"hs_break"'); $g = @(& $ev '"ev":"hs_break_gift"'); $bad = @($g | Where-Object { -not $_.data.ok })
    & $say ($b.Count -and $g.Count -eq 3 * $b.Count -and -not $bad) "Shatter: $($b.Count) casts with a Break, gifts to $(@($g | ForEach-Object { $_.data.hero }) -join ', '), $($bad.Count) failed"
}

# The co-op effects of the starting skills. One that never came on leaves no line of its own, so each one is looked for.
function Show-HeroSkills($ev, $turns, $def, $only) {
    if ($only -eq "ap") { Show-Ap $ev; return }
    if ($only -eq "new") { Show-New $ev $turns; return }
    if ($only -eq "solo") { Show-Solo $ev $turns $def; return }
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
$peer = $null
$planned = @{}; $ended = @{}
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
    if (-not $PSBoundParameters.ContainsKey("MaxTurns")) { $MaxTurns = 73 }; if (-not $PSBoundParameters.ContainsKey("TimeoutSec")) { $TimeoutSec = 800 }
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
        $only = $(if ($HeroSkills -and $stage -match '^(fire|ice|lightning|earth|light|skills|ap|new|solo)-host$') { $Matches[1] } else { "" })
        $limit = $(if ($group) { $GroupTurns } elseif ($only -eq "skills") { 42 } elseif ($only -eq "ap") { 36 } elseif ($only -eq "new") { 34 } elseif ($only -eq "solo") { 50 } elseif ($only -eq "fire") { 16 } elseif ($only) { 11 } else { $MaxTurns })
        $useActs = $skillActs
        if ($only -eq "skills") { $useActs = @($skillActs | Where-Object { $_.skill -ne "Mayhem" }) + @(@{ hero = "Lune"; type = "skill"; skill = "Electrify"; combo = @("perfect", "success") }) }
        elseif ($only -eq "ap") { $useActs = @($skillActs | Where-Object { $_.hero -ne "Lune" -and $_.skill -ne "UnleashCharge" }) + @("Immolation", "ThermalTransfer", "Thunderfall", "Mayhem", "ThermalTransfer", "Electrify" | ForEach-Object { @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") } }) }
        elseif ($only -eq "new") {   # Maelle hits the second enemy, so that Wildfire's critical chance shows on more than one
            $useActs = @($skillActs | Where-Object { $_.hero -ne "Lune" -and $_.skill -ne "UnleashCharge" } | ForEach-Object { $a = @{} + $_; if ($a.hero -eq "Maelle") { $a.target = "enemy:1" }; $a }) +
                       @("Wildfire", "RockSlide", "Rebirth" | ForEach-Object { $a = @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") }; if ($_ -eq "Rebirth") { $a.target = "hero:Frey" }; $a })
        }
        elseif ($only -eq "solo") {   # without F7 and without another player: one boss, Gustave's six later skills, Lune's two starting ones
            $useActs = @($skillActs | Where-Object { $_.hero -notin "Lune", "Frey" }) + @("Immolation", "IceGust", "Immolation", "Immolation", "IceGust", "IceGust" | ForEach-Object { @{ hero = "Lune"; type = "skill"; skill = $_; combo = @("perfect", "success") } }) +
                       @("Powerful_Gustave", "MarkingShot_Gustave", "PerfectRecovery_Gustave", "FromFire_Gustave", "StrikeStorm_Gustave", "PerfectBreak_Gustave" | ForEach-Object { @{ hero = "Frey"; type = "skill"; skill = $_; combo = @("perfect", "success") } })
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
            if ($only -eq "skills") {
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
            $sc.max_turns = $limit + 3; $sc.wait_players = 1
            $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=$Seed", "-e33updates=off")
            if ($only -eq "solo") { $sc.wait_players = 0; $sc.launch_args = @("-e33solo=1", "-e33seed=$Seed", "-e33updates=off") }
            $script = Join-Path $dir "fakeclient.json"
            $fake = [ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @()
                actions = @(@{ type = "attack" }); defense_turns = $defNow }
            if ($HeroSkills -and -not $boss) { $fake.actions = @($useActs | Where-Object { $_.hero -in "Lune", "Sciel" }) }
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
        if ($HeroSkills -and -not $boss) { Show-HeroSkills $ev $turns $def $only }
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
        $broken = @(@(& $ev '"ev":"tr_part_flip"') + @(& $ev '"ev":"tr_status".*"do":"(edit|remove)"') | ForEach-Object { [int]$_.turn; [int]$_.turn + 1 } | Sort-Object -Unique)
        $planned[$stage] = $broken
        $other = @($fixes | Where-Object { $broken -notcontains $_.turn })
        Write-Host "   turns the mod had to correct: $($fixes.Count)$(if ($fixes) { ' (turn ' + (@($fixes | ForEach-Object { $_.turn }) -join ', ') + ')' })$(if ($Gauntlet) { ", $($other.Count) of them not planned by the test" })"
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
            foreach ($e in @(& $ev '"ev":"(?:hs|pi)_(death_bomb|healing_mark|sos_shell|ap|ally_ap|cleanse|parry_ap|damage|foretell|foretell_used|omen|omen_damage|omen_heal|twilight|fury|intervention|parry|parry_burn|parry_lost|parry_skill|parry_damage|counter_shield|egide_heal|fleuret_shields|next_hit|spark_burn|swift_ap|mezzo|mezzo_forte|curse|payback_break|ap|full_ap|powerful|mark_ap|mark_charge|team_heal|crit_ap|shell|defenseless|rebirth|rush|regen|regen_heal|burn|mark|shield|stun|second_turn|mayhem|mayhem_added|mayhem_hits|mayhem_burn|mayhem_shield|mayhem_heal|mayhem_raised|stains)"')) {
                $x = $e.data; $k = [int]$e.turn
                $say1 = @("spot", "unit", "ally", "hero", "enemy", "skill", "spent", "element", "kind", "critical", "of", "landed", "amount", "after", "ok") | Where-Object { $null -ne $x.$_ } | ForEach-Object { "$($x.$_)" -replace '^BP_(EnemyBattle_)?|_C$', '' }
                $did[$k] += " [$($e.ev.Substring(3)) $($say1 -join ' ')]"
            }
        }
        foreach ($t in $turns) {
            if ($t.turn -gt $limit) { continue }
            $d = @($def | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { $h = "$($_.data.spot):$($_.data.hit)"; "${h}:$(if ($grey -contains "$($_.turn):$h") { 'grey' } else { $_.data.result })" } | Sort-Object -Unique) -join " "
            $l = @($lost | Where-Object { $_.turn -eq $t.turn } | ForEach-Object { "$($_.data.spot):$([math]::Round([double]$_.data.lost, 1))" } | Sort-Object -Unique) -join " "
            $h = @($t.data.state.players | Sort-Object spot | ForEach-Object { "$($_.spot):$([math]::Round([double]$_.hp, 1))/$([math]::Round([double]$_.ap, 1))/$($_.shield)" }) -join " "
            $fight[$stage][[int]$t.turn] = "$($t.data.actor) | defenses $d | enemies lost $l$(if ($Gauntlet) { " | hp/ap/shield $h" })$(if ($HeroSkills) { " | shields $(@($t.data.state.players | Sort-Object spot | ForEach-Object { "$($_.spot):$($_.shield)" }) -join ' ') | effects$($did[[int]$t.turn])" })"
        }
    }
    foreach ($pre in "", "group-", "boss-", "boss2-", "boss3-", "boss4-") {
        $x = $fight["${pre}host"]; $y = $fight["${pre}client"]
        if (-not $x -or -not $y) { continue }
        $limit = $(if ($pre -eq "group-") { $GroupTurns } else { $MaxTurns }); $skip = @($planned["${pre}client"])
        if ($ended["${pre}host"] -and $ended["${pre}host"] -eq $ended["${pre}client"]) { $limit = [math]::Min($limit, $ended["${pre}host"]) }   # a Petank runs away
        $both = @($x.Keys | Where-Object { $y.ContainsKey($_) } | Sort-Object)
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
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
