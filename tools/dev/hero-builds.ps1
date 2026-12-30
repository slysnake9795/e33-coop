# Each player builds only their own hero (level, pictos, weapon, skills), and only the host picks who has which hero. Tested on one PC.
#   powershell -ExecutionPolicy Bypass -File hero-builds.ps1 -Build "...\build-NN"
# Two launches of about 3 minutes, then a person plays:
#   leader: the game is Dan's side. More pictos and weapons in the bag, both heroes ten levels up, seven more skills learned by Lune, beside an expedition flag. A stand-in joins as Lune's
#           player. Gustave changes his weapon; Lune's picto is taken off and taken by Gustave (both must be undone); Lune goes to the host and back; the
#           stand-in sends Lune as she was before (accepted) and Gustave (refused); the order of the team changes (nobody loses a hero). Recorded.
#   joined: the game joins that recording as Lune's player. What the host did arrives; Lune's weapon goes out; Gustave's picto taken off, or taken by Lune,
#           is undone; the team changed here goes back. Then two beeps: a person opens the menus and tries it on Lune and on Gustave. F9 ends it.
# With -Menus, shorter, and a person plays both launches: F5 (who plays which hero) as the host and as the second player, and the other player's hero,
# which has to be grey and closed in the game's own menus. Nothing else is tried. The mod also writes down what the hero menus are made of.
# With -Curator, the same two launches in the camp, beside the Curator: his weapon upgrades and his Lumina page, closed for the other player's hero. With all four heroes, Lune
# is the second player's: he wasn't in the camp with only Gustave and Lune in the team (build 121), and was there with Maelle and Sciel (build 116).
# Loads the COPY of a save that the other tests use (e33coop-test\REPEAT.sav), autosave off. Saves and the installed build are put back at the end, also
# after an error or Ctrl+C. Needs fakepeer.exe (CI artifact e33coop-tools) under this script's folder.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [int]$TimeoutSec = 600,
    [int]$HandsSec = 600,
    [int]$PictureEvery = 5,
    [switch]$Menus,
    [switch]$Curator,
    [string]$FakePeer = "",
    [string]$Win64 = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Binaries\Win64",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
if ($Curator) { $Menus = $true }
Add-Type -AssemblyName System.Drawing
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"   # same name as four-heroes.ps1: either script puts back what the other one left
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
if (-not $FakePeer) { $FakePeer = Get-ChildItem $PSScriptRoot -Recurse -Filter "fakepeer.exe" | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { $_.FullName } }
if (-not $FakePeer) { Write-Host "STOP: fakepeer.exe not found under $PSScriptRoot"; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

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
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}

function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 8)) }   # no BOM
function Soft($until, $n = 1, $timeout = 15) { @{ do = "wait"; until = $until; is = ">=$n"; timeout = $timeout; soft = $true } }
function Do-Build($op, $hero, $other = "") { @{ do = "build"; op = $op; character = $hero; other = $other } }
# What the log of one side says.
function Show-Bag($log) {
    $b = @(Select-String -Path $log -Pattern '"ev":"tr_build_report"' | ForEach-Object { $_.Line | ConvertFrom-Json }) | Select-Object -Last 1
    if (-not $b) { Write-Host "   TEST not known what Lune had to change"; return }
    $d = $b.data
    $learned = @("$($d.skills)" -split ', ' | Where-Object { $_ -like 'UnlockedSkills*' }).Count
    Write-Host "   $(if ($d.weapons -ge 2) { 'OK ' } else { 'TEST' }) Lune has $($d.weapons) weapons to choose from"
    Write-Host "   $(if ($d.pictos -ge 3) { 'OK ' } else { 'TEST' }) and $($d.pictos) pictos"
    Write-Host "   $(if ($learned -gt $d.equipped -or $d.skill_points -gt 0) { 'OK ' } else { 'TEST' }) and $learned learned skills, $($d.equipped) of them equipped, $($d.skill_points) skill points"
    Write-Host "       and is level $($d.level) with $($d.assigned) attribute points spent, so the rest should be free"
}
function Show-Leader($log) {
    $ev = { param($p) @(Select-String -Path $log -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $ops = @(& $ev '"ev":"tr_build_op"')
    foreach ($o in $ops | Where-Object { -not $_.data.ok }) { Write-Host "   TEST a step of the test did not work: $($o.data.op) on $($o.data.character) ($($o.data.info))" }
    $flag = @(& $ev '"ev":"tr_to_flag"') | Select-Object -First 1
    Write-Host "       beside an expedition flag: $(if ($flag.data.ok) { 'yes' } else { "no, $($flag.data.why)" })"
    $join = @(& $ev '"ev":"tr_step",.*"do":"wait_join"') | Select-Object -First 1
    $after = { param($p) @(& $ev $p | Where-Object { $join -and $_.ts -gt $join.ts }) }
    $heroes = @(& $after '"ev":"coop_heroes"')
    & $say ($heroes -and $heroes[0].data.given -match 'Lune=1' -and $heroes[0].data.given -match 'Frey=0') "the host's game gave the heroes out: $($heroes[0].data.given) (Frey is Gustave, 0 the host, 1 the second player)"
    $off = @(& $after '"ev":"coop_build_offer"')
    & $say (@($off | Where-Object { $_.data.names -match 'Frey' -and $_.data.reason -eq 'menu' }).Count) "Gustave's new weapon went to the second player"
    $und = @(& $after '"ev":"coop_build_undone"' | Where-Object { $_.data.name -eq 'Lune' })
    & $say ($und.Count -ge 1 -and -not @($und | Where-Object { -not $_.data.ok }).Count) "the host can't change Lune: undone $($und.Count) times, completely $(@($und | Where-Object { $_.data.ok }).Count) times"
    $item = @(& $after '"ev":"coop_build_item_worn"' | Where-Object { $_.data.guest -eq 'Frey' }) | Select-Object -First 1
    & $say ($item.data.ok) "Gustave gave back the picto he took from Lune: $($item.data.item)"
    $acc = @(& $after '"ev":"coop_build_accepted"' | Where-Object { $_.data.names -match 'Lune' })
    & $say ($acc -and $acc[0].data.applied -ge 1) "Lune's changes from the second player were taken over"
    & $say (@(& $after '"ev":"coop_build_rejected"').Count) "a change to Gustave from the second player was refused"
    $lost = @(& $after '"ev":"coop_build_diff"')
    & $say (-not $lost.Count) "every hero is afterwards exactly as sent: $(if ($lost) { ($lost | ForEach-Object { "$($_.data.name): " + (($_.data.mine_theirs | Select-Object -First 3 | ForEach-Object { "$($_.path) $($_.mine) not $($_.theirs)" }) -join ', ') }) -join '; ' } else { 'yes' })"
    $last = $heroes | Select-Object -Last 1
    & $say ($heroes.Count -ge 2 -and $last.data.party -eq 'Lune,Frey' -and -not $last.data.given) "with the order of the team changed, everyone kept their hero"
    Show-Rest $ev
}
function Show-Joined($log, $peerLog) {
    $ev = { param($p) @(Select-String -Path $log -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    $ops = @(& $ev '"ev":"tr_build_op"')
    foreach ($o in $ops | Where-Object { -not $_.data.ok }) { Write-Host "   TEST a step of the test did not work: $($o.data.op) on $($o.data.character) ($($o.data.info))" }
    $key = @(& $ev '"ev":"tr_step",.*"do":"wait_key"') | Select-Object -First 1
    $alone = { param($p) @(& $ev $p | Where-Object { -not $key -or $_.ts -lt $key.ts }) }
    $hands = { param($p) @(& $ev $p | Where-Object { $key -and $_.ts -gt $key.ts }) }
    $got = @(& $alone '"ev":"coop_build_applied"')
    & $say (@($got | Where-Object { $_.data.names -match 'Frey' -and $_.data.applied -ge 1 }).Count) "Gustave's new weapon arrived here"
    $odd = @(& $alone '"ev":"coop_build_hash_mismatch"')
    & $say (-not $odd.Count) "heroes are afterwards the same as at the host's: $(if ($odd) { ($odd | ForEach-Object { $_.data.name } | Sort-Object -Unique) -join ', ' + ' differ' } else { 'yes' })"
    $off = @(& $alone '"ev":"coop_build_offer"')
    $peer = if (Test-Path $peerLog) { @(Select-String -Path $peerLog -Pattern '"ev":"recv".*"type":"BuildOffer"').Count } else { 0 }
    & $say ($off -and $peer) "Lune's new weapon went out by itself: sent $($off.Count), arrived at the host's $peer (with yours)"
    $und = @(& $alone '"ev":"coop_build_undone"' | Where-Object { $_.data.name -eq 'Frey' })
    & $say ($und.Count -ge 1 -and -not @($und | Where-Object { -not $_.data.ok }).Count) "she can't change Gustave: undone $($und.Count) times, completely $(@($und | Where-Object { $_.data.ok }).Count) times"
    $item = @(& $alone '"ev":"coop_build_item_worn"' | Where-Object { $_.data.guest -eq 'Lune' }) | Select-Object -First 1
    & $say ($item.data.ok) "Lune gave back the picto she took from Gustave: $($item.data.item)"
    $team = @(& $alone '"ev":"coop_party_applied"' | Where-Object { $_.data.why -eq 'explore' })
    & $say ($team.Count -ge 2 -and -not @($team | Where-Object { -not $_.data.ok }).Count) "the team follows the host's: $($team.Count) times (2 expected: changed there, changed here)"
    # By hand
    if (-not $key) { & $say $false "the part with your hands on it was not reached"; Show-Rest $ev; return }
    Show-Bag $log
    $seen = @(& $hands '"ev":"tr_build_seen"')
    $kinds = [ordered]@{ "attribute points" = "Attribute"; "skills" = "Skill|CharacterActions"; "Luminas" = "PassiveEffect|Lumina"; "weapon" = "WEAPON"; "pictos" = "PICTO" }
    foreach ($who in "Lune", "Frey") {
        $name = if ($who -eq "Lune") { "Lune" } else { "Gustave" }
        $did = @{}
        foreach ($s in $seen | Where-Object { $_.data.hero -eq $who -and $_.data.menu }) {
            foreach ($c in $s.data.now_before) {
                $what = if ($c.path -match 'EquippedItems') { if ("$($c.mine) $($c.theirs)" -match '(im|am)\b') { "WEAPON" } else { "PICTO" } } else { $c.path }
                foreach ($k in $kinds.Keys) { if ($what -match $kinds[$k]) { $did[$k] = $true; break } }
            }
        }
        Write-Host "       you changed on ${name}: $(if ($did.Count) { ($did.Keys | Sort-Object) -join ', ' } else { 'nothing' })"
        if ($who -eq "Lune") {
            $not = @("attribute points", "skills", "weapon", "pictos" | Where-Object { -not $did[$_] })
            if ($not) { Write-Host "       not changed on Lune, so not tested: $($not -join ', ')" }
        }
        if (-not $did.Count) { continue }
        if ($who -eq "Lune") {
            $sent = @(& $hands '"ev":"coop_build_offer"' | Where-Object { $_.data.names -match 'Lune' })
            & $say $sent.Count "Lune's changes went to the host: $($sent.Count) times"
        } else {
            $back = @(& $hands '"ev":"coop_build_undone"' | Where-Object { $_.data.name -eq 'Frey' })
            & $say ($back -and -not @($back | Where-Object { -not $_.data.ok }).Count) "Gustave's changes were undone: $($back.Count) times"
        }
    }
    $wrong = @(& $hands '"ev":"coop_build_offer"' | Where-Object { $_.data.names -match 'Frey' })
    & $say (-not $wrong.Count) "nothing about Gustave went to the host: $(-not $wrong.Count)"
    Show-Rest $ev
}
function Show-Menus($log, $leader) {
    $ev = { param($p) @(Select-String -Path $log -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    $say = { param($ok, $text) Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
    foreach ($o in @(& $ev '"ev":"tr_build_op"') | Where-Object { -not $_.data.ok }) { Write-Host "   TEST a step of the test did not work: $($o.data.op) on $($o.data.character) ($($o.data.info))" }
    $key = @(& $ev '"ev":"tr_step",.*"do":"wait_key"') | Select-Object -First 1
    if (-not $key) { & $say $false "the part with your hands on it was not reached"; Show-Rest $ev; return }
    $hands = { param($p) @(& $ev $p | Where-Object { $_.ts -gt $key.ts }) }
    $other = if ($leader) { "Lune" } elseif ($Curator) { "(Frey|Maelle|Sciel)" } else { "Frey" }
    $name = if ($leader) { "Lune" } elseif ($Curator) { "a hero of the host" } else { "Gustave" }
    # F5
    $open = @(& $hands '"ev":"hero_menu",' | Where-Object { $_.data.open })
    $given = @(& $hands '"ev":"coop_owner_reassigned"')
    if (-not $open) { if (-not $Curator) { Write-Host "       F5 was not pressed, so its menu is not tested" } }
    else {
        & $say (-not @($open | Where-Object { -not $_.data.panel }).Count) "F5 opened the menu $($open.Count) times"
        if ($leader) {
            Write-Host "       heroes given away in it: $($given.Count) times$(if ($given) { ', last ' + $given[-1].data.character + ' to player ' + $given[-1].data.player + ' (0 you, 1 the second player)' })"
        } else { & $say (-not $given.Count) "nothing could be changed in it as the second player" }
    }
    # The game's own menus. While the host has Lune, she is the host's own hero and doesn't count.
    $theirs = { param($e) $last = $given | Where-Object { $_.data.character -match "^$other$" -and $_.ts -lt $e.ts } | Select-Object -Last 1; -not $last -or $last.data.player -ne $(if ($leader) { 0 } else { 1 }) }
    if ($Curator) {
        $talks = @(& $hands '"ev":"coop_interaction",.*Curator').Count
        if (-not $talks) { Write-Host "   TEST nobody talked to the Curator" }
        $cards = @(& $hands '"ev":"menu_lock",.*"cards":true')
        $pages = @(& $hands '"ev":"menu_lock_page"')
        if ($cards) {
            $grey = @($cards | Where-Object { $_.data.greyed -match ":$other" })
            & $say $grey.Count "Lumina page: $name was grey ($((($grey | ForEach-Object { $_.data.greyed }) | Sort-Object -Unique) -join '; '))"
        } else { & $say $false "the mod did not recognize the Lumina page$(if ($pages) { ', it saw: ' + (($pages | ForEach-Object { "$($_.data.class) [$($_.data.cards)]" } | Sort-Object -Unique) -join '; ') }), or it was not opened" }
        Write-Host "       clicks on ${name}'s card there refused: $(@(& $hands '"ev":"menu_lock_blocked",.*"card":true').Count) times (0 is fine, a grey card may not take the click at all)"
        $spent = @(& $hands '"ev":"coop_economy_delta"')
        Write-Host "       spent and sent to the other player: $(if ($spent) { ($spent | ForEach-Object { $_.data.parts }) -join '; ' } else { 'nothing' })"
        $lum = @(& $hands '"ev":"tr_build_seen"' | Where-Object { @($_.data.now_before | Where-Object { $_.path -match 'LuminaFrom' }).Count })
        Write-Host "       Lumina points given to: $(if ($lum) { (($lum | ForEach-Object { $_.data.hero }) | Sort-Object -Unique) -join ', ' } else { 'nobody' })"
        $theirLum = @($lum | Where-Object { $_.data.hero -match "^$other$" })
        & $say (-not $theirLum.Count) "no Lumina point went to ${name}: $(-not $theirLum.Count)"
        $sent = @(& $hands '"ev":"coop_build_offer"')
        Write-Host "       own heroes sent to the other player: $(if ($sent) { (($sent | ForEach-Object { $_.data.names }) | Sort-Object -Unique) -join '; ' } else { 'none' })"
    }
    $lock = @(& $hands '"ev":"menu_lock",' | Where-Object { -not $_.data.cards -and (& $theirs $_) })
    if (-not $lock) { Write-Host "       no menu of the game was opened, so the grey hero is not tested"; Show-Rest $ev; return }
    $grey = @($lock | Where-Object { $_.data.greyed -match ":$other" })
    & $say $grey.Count "$name was grey in: $((($grey | ForEach-Object { $_.data.pages }) | Sort-Object -Unique) -join '; ')"
    $open = @($lock | Where-Object { $_.data.shows -match ":$other" })
    & $say (-not $open.Count) "pages that showed ${name}: $(if ($open) { (($open | ForEach-Object { $_.data.pages }) | Sort-Object -Unique) -join '; ' } else { 'none' })"
    $keys = @(& $hands '"ev":"menu_lock_step"').Count
    Write-Host "       Q or E pressed on a hero page: $keys times$(if (-not $keys) { ', so not tested' })"
    $turned = @(& $hands '"ev":"menu_lock_redirect"' | Where-Object { & $theirs $_ })
    if ($turned) { & $say (-not @($turned | Where-Object { -not $_.data.to }).Count) "$name replaced by one's own hero before the page showed: $($turned.Count) times ($((($turned | ForEach-Object { $_.data.where }) | Sort-Object -Unique) -join ', '))" }
    $back = @(& $hands '"ev":"menu_lock_put_back"' | Where-Object { & $theirs $_ })
    & $say (-not $back.Count) "pages that had to be put back afterwards: $($back.Count)"
    $no = @(& $hands '"ev":"menu_lock_blocked"')
    Write-Host "       refused: $name on the team page $(@($no | Where-Object { $_.data.class -match 'Team' }).Count) times, a picto that $name wears $(@($no | Where-Object { $_.data.class -match 'Pictos' }).Count) times"
    $miss = @(& $ev '"ev":"menu_lock_gate"' | Where-Object { -not $_.data.ok })
    if ($miss) { Write-Host "   BAD the game has no such function: $(($miss | ForEach-Object { "$($_.data.class).$($_.data.function)" } | Sort-Object -Unique) -join ', ')" }
    $changed = @(& $hands '"ev":"tr_build_seen"' | Where-Object { $_.data.hero -match "^$other$" -and $_.data.menu -and (& $theirs $_) })
    & $say (-not $changed.Count) "nothing on $name could be changed: $(-not $changed.Count)"
    $slow = ($lock | ForEach-Object { $_.data.ms } | Measure-Object -Maximum).Maximum
    Write-Host "       looking at the menus took $([math]::Round($slow, 1)) ms at most, $(@(& $ev '"ev":"menu_map"').Count) kinds of menu parts written down"
    Show-Rest $ev
}
function Show-Rest($ev) {
    $bad = @(& $ev '"ev":"coop_build_equip"' | Where-Object { -not $_.data.ok })
    if ($bad) { Write-Host "       the game refused to put something on: $(($bad | ForEach-Object { "$($_.data.name) $($_.data.item)" } | Sort-Object -Unique) -join ', ')" }
    foreach ($e in @(& $ev '"ev":"coop_build_error"')) { Write-Host "   BAD error: $($e.data.what)" }
    foreach ($t in @(& $ev '"ev":"tr_soft_timeout"')) { Write-Host "       waited in vain for: $($t.data.until)" }
    $end = @(& $ev '"ev":"tr_result"')
    foreach ($r in $end) { Write-Host "   $(if ($r.data.reason -eq 'explore done') { 'OK ' } else { 'BAD' }) the run ended: $($r.data.reason)" }
    if (-not $end) { Write-Host "       the game was closed, or stopped, before the end of the run" }
}

$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-builds"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$was = $null
$savesOk = $true
$peer = $null
$rec = Join-Path $safe "recording.jsonl"
$snapshot = Join-Path $safe "joined-snapshot.sav"   # a save: not in the zip
$wait = @{ do = "wait_world"; s = 3; timeout = 150 }
$hands = @{ do = "wait_key"; exit_key = $true; watch = @(if ($Curator) { "Lune", "Frey", "Maelle", "Sciel" } else { "Lune", "Frey" }); timeout = $HandsSec; soft = $true }, @{ do = "wait"; s = 6 }
if ($Menus) { $PictureEvery = 2 }
$place = @(@{ do = "to_flag" })
if ($Curator) { $place = @{ do = "change_map"; level = "Level_Camp_Main" }, @{ do = "wait"; s = 5 }, $wait, @{ do = "teleport"; pos = @(-3981, 272, 200); yaw = 143 }, @{ do = "wait"; s = 3 },
    @{ do = "teleport"; pos = @(-4507, 348, 200); yaw = 143 }, @{ do = "wait"; s = 3 }, @{ do = "teleport"; pos = @(-5950, 1490, 200); yaw = 122 } }   # he is only loaded once a hero is near: up to him in steps, over ground that was walked in a test; the last one is where a talk with him was started
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($stage in "leader", "joined") {
        $dir = Join-Path $batch $stage
        New-Item -ItemType Directory -Force $dir | Out-Null
        $leader = $stage -eq "leader"
        $sc = [ordered]@{
            name = "hero_builds_$stage"; timeout_s = $TimeoutSec; max_turns = 40; close_pause = $true
            actions = @(@{ type = "attack" }); defense = @("fail"); immortal_heroes = $true; expect = @{ battle_end = "any" }
        }
        $steps = @()
        $limit = $TimeoutSec
        if ($leader) {
            $sc.save = "e33coop-test/REPEAT"
            $sc.launch_args = @("-e33role=host", "-e33port=7777", "-e33ownheroes=1", "-e33freewalk=1", "-e33freefights=0", "-e33seed=1234", "-e33updates=off")
            $team = @(if ($Curator) { "Frey", "Lune", "Maelle", "Sciel" } else { "Frey", "Lune" })
            if ($Curator) { $sc.add_heroes = @("Maelle", "Sciel"); $sc.party = $team; $sc.launch_args += "-e33owners=Lune:1" }
            $steps += $wait, @{ do = "set_party"; party = $team }, (Do-Build "stock" "Lune"), (Do-Build "materials" "Lune"), (Do-Build "levels" "Lune"), (Do-Build "levels" "Frey")
            $steps += @("HealingLight", "EarthQuake", "Thunderfall", "Electrify", "ThermalTransfer", "Wildfire", "Mayhem" | ForEach-Object { Do-Build "learn" "Lune" "/Game/Gameplay/SkillTree/Content/Lune/Skills/DA_Skill_Lune_$_.DA_Skill_Lune_$_" })
            $steps +=
                (Do-Build "picto" "Lune"), (Do-Build "picto" "Frey"), @{ do = "build"; op = "reset_attributes"; character = "Lune" }, @{ do = "build"; op = "reset_attributes"; character = "Frey" },
                @{ do = "to_flag" }, @{ do = "wait"; s = 6 }, $wait
            $steps += @{ do = "wait_join"; players = 1; timeout = 200 }, $wait, @{ do = "wait"; s = 8 }
            if ($Menus) {
                $limit = $sc.timeout_s = $TimeoutSec + $HandsSec
                if ($Curator) { $steps += $place; $steps += @{ do = "wait"; s = 4 } }
                $steps += $hands
            } else {
            $steps += (Do-Build "weapon" "Frey"), (Soft "build_offers_authoritative"), @{ do = "wait"; s = 3 }
            $steps += (Do-Build "picto_off" "Lune"), (Soft "builds_reverted"), @{ do = "wait"; s = 4 }
            $steps += (Do-Build "picto_from" "Frey" "Lune"), (Soft "build_items_given_back"), @{ do = "wait"; s = 4 }
            # Lune is the host's for a moment, so that the second player gets her changed and then sends her as she was before.
            $steps += @{ do = "reassign"; index = 1 }, @{ do = "wait"; s = 3 }, (Do-Build "weapon" "Lune"), (Do-Build "picto_off" "Lune"), (Do-Build "skill_off" "Lune"), (Soft "build_offers_authoritative" 2), @{ do = "wait"; s = 5 }
            $steps += @{ do = "reassign"; index = 1 }, (Soft "builds_rejected"), @{ do = "wait"; s = 4 }
            $steps += @{ do = "set_party"; party = @("Lune", "Frey") }, @{ do = "wait"; s = 8 }
            }
            $script = Join-Path $dir "fakeclient.json"
            Save-Json $script ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true
                actions = @(@{ type = "attack" }); defense = @("fail")
                build_send = @(if (-not $Menus) { @{ after_ok = 2; back = "Lune"; from = 1; names = @("Lune") }, @{ after_ok = 2; back = "Lune"; names = @("Frey") } }) })
            $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", $script, "--record", $rec, "--save-out", $snapshot)
        } else {
            if (-not (Test-Path $rec) -or -not (Test-Path $snapshot)) { Write-Host "BAD '$stage' skipped: the leader's launch left no recording"; continue }
            # The end of that session is left out: here the host stays. The states it sent are files beside the recording.
            $play = Join-Path $safe "replay.jsonl"
            $lines = @([IO.File]::ReadAllLines($rec) | Where-Object { $_ -notmatch '"type":"Bye"' })
            if ($Menus) {   # up to where the person began to give the heroes out, or went to the camp: here Lune stays the second player's and goes there alone
                $cut = 0..($lines.Count - 1) | Where-Object { ($lines[$_] -match '"type":"Owners","battle":0' -and $lines[$_] -match '"char":"Lune","player":0') -or ($Curator -and $lines[$_] -match '"type":"MapChange"') } | Select-Object -First 1
                if ($null -ne $cut -and $cut -gt 0) { $lines = $lines[0..($cut - 1)] }
            }
            [IO.File]::WriteAllLines($play, [string[]]$lines)
            Get-ChildItem (Join-Path $batch "leader") -Filter "build-*.sav" | ForEach-Object { Copy-Item $_.FullName (Join-Path $safe ("joined-snapshot_" + $_.Name)) }
            $limit = $TimeoutSec + $HandsSec
            $sc.timeout_s = $limit
            $sc.join = $true
            $sc.launch_args = @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33join=1", "-e33ownheroes=1", "-e33freewalk=1", "-e33freefights=0", "-e33updates=off")
            if ($Menus) { $steps += $wait, @{ do = "wait"; s = 10 }; $steps += $place; $steps += @{ do = "wait"; s = 4 }, (Do-Build "points" "Lune"), (Do-Build "report" "Lune"); $steps += $hands }
            else {
            $steps += $wait, (Soft "parties_applied" 1 240), @{ do = "wait"; s = 6 }
            $steps += (Do-Build "weapon" "Lune"), (Soft "build_offers_sent"), @{ do = "wait"; s = 3 }
            $steps += (Do-Build "picto_off" "Frey"), (Soft "builds_reverted"), @{ do = "wait"; s = 4 }
            $steps += (Do-Build "picto_from" "Lune" "Frey"), (Soft "build_items_given_back"), @{ do = "wait"; s = 4 }
            $steps += @{ do = "set_party"; party = @("Frey", "Lune") }, (Soft "parties_applied" 2), @{ do = "to_flag" }, @{ do = "wait"; s = 4 }, (Do-Build "points" "Lune"), (Do-Build "report" "Lune")
            $steps += $hands
            }
            $peerArgs = @("host", "--port", "7777", "--replay", $play, "--snapshot", $snapshot, "--paced", "1", "--pilot-rate", "20")
        }
        $sc.explore = $steps
        if ($Menus) { $sc.launch_args += "-e33menumap=1" }
        $peerArgs += @("--timeout", "$($limit + 240)", "--log", (Join-Path $dir "fakepeer.jsonl"))
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario $sc
        $peer = $null
        if (-not $leader) { $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden }
        Write-Host "Launch '$stage': $(if ($leader) { "your side, a stand-in plays Lune$(if ($Menus) { '. Come back for the two beeps' })" } else { 'her side, a recording plays you. Come back for the two beeps' }). It loads by itself."
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
        if (-not $was) {
            # Now, and not earlier: Steam may bring saves from its cloud just before the game starts.
            Copy-Item $Saves (Join-Path $safe "saves") -Recurse
            $was = Get-Files (Join-Path $safe "saves")
        }
        $log = $null; $ready = $false
        $yours = $false
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit + 120) {
            Start-Sleep $PictureEvery
            if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
            if ($log -and -not $ready) {
                try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"tr_step"' -Quiet } catch { }
                if ($ready) { Write-Host "   Running, nothing to press yet." }
            }
            if ($leader -and $ready -and -not $peer) {
                $there = $false
                try { $there = Select-String -Path $log.FullName -Pattern '"ev":"tr_step",.*"do":"wait_join"' -Quiet } catch { }
                if ($there) { $peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden; Write-Host "   The stand-in player joins now." }
            }
            if (($Menus -or -not $leader) -and $ready -and -not $yours) {
                try { $yours = Select-String -Path $log.FullName -Pattern '"ev":"tr_step",.*"do":"wait_key"' -Quiet } catch { }
                if ($yours) {
                    try { [Console]::Beep(900, 300); [Console]::Beep(1200, 500) } catch { }
                    if (-not $leader) { Show-Bag $log.FullName }
                    if ($Curator) { Write-Host "   YOUR TURN, as $(if ($leader) { 'the host (Gustave)' } else { 'Lune' }). Talk to the Curator, open Upgrade Lumina. Click $(if ($leader) { 'Lune, who should be grey' } else { 'Gustave, Maelle and Sciel, who should be grey' }). Give a point to your own hero, upgrade one tint, leave. Then his weapon page, press Q and E. Leave, then press F9." }
                    elseif ($Menus -and $leader) { Write-Host "   YOUR TURN, as the host (Gustave). F5: give Lune to yourself and back. Then try to open Lune in the game's menus. Close them, then press F9." }
                    elseif ($Menus) { Write-Host "   YOUR TURN, as Lune. F5: you can only look. Then change something on Lune, and try to open Gustave. Close the menus, then press F9." }
                    else { Write-Host "   YOUR TURN, as Lune: change her points, skills, pictos and weapon, then try the same on Gustave. Close the menus, then press F9." }
                }
            }
            if ($ready) { Save-Picture $dir }
            # After a crash the game stays open behind a "Fatal Error" window until someone clicks it away.
            if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { Start-Sleep 10; break }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "BAD still open (crash or timeout), closing it"; Stop-Process -Name $proc -Force }
        Start-Sleep 6   # let Steam notice, and the stand-in finish its file
        if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
        Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Write-Host "BAD the game crashed, crash file copied" }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if (-not $log) { Write-Host "BAD the mod wrote no log"; continue }
        if ($Menus) { Show-Menus $log.FullName $leader }
        elseif ($leader) { Show-Leader $log.FullName } else { Show-Joined $log.FullName (Join-Path $dir "fakepeer.jsonl") }
        Get-ChildItem $dir -Filter "build-*.sav" | Where-Object { -not $leader } | Remove-Item
    }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    Copy-Item $keep $dll -Force
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back) { Remove-Item $keep }
    if ($was) {
        try {
            $now = Get-Files $Saves
            $changed = @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            $extra = @($now.Keys | Where-Object { -not $was.ContainsKey($_) })
            foreach ($f in $changed) { $to = Join-Path $Saves $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe "saves/$f") $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $Saves $f) $to -Force }
            $now = Get-Files $Saves
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out$(if ($changed -or $extra) { " (copy kept in $safe)" })"
            if ($savesOk -and -not $changed -and -not $extra) { Remove-Item (Join-Path $safe "saves") -Recurse -Force }
        } catch { $savesOk = $false; Write-Host "BAD could not check the saves: $($_.Exception.Message). The copy is in $safe" }
    }
}
if (Test-Path $rec) { Copy-Item $rec (Join-Path $batch "recording.jsonl") }
Get-ChildItem $safe -File -ErrorAction SilentlyContinue | Remove-Item   # the test's own copies; the folder with Dan's saves stays if something had to be put back
if ((Test-Path $safe) -and -not (Get-ChildItem $safe)) { Remove-Item $safe }
Get-ChildItem $batch -Recurse -Filter "build-*.sav" | Remove-Item
[IO.File]::WriteAllText((Join-Path $batch "restored.txt"), "normal build back: $back`r`nsaves as they were: $savesOk`r`n")
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host ($back -and $savesOk)
