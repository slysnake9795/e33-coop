# Hero armor and Magic Defense, see docs/DECISIONS.md D76. Two launches, both by themselves. First the fight, with the menus left as the game has them, so that nothing in them can stop it: Gustave and Lune at level 20 against the Lampmaster, which hits with its sword (physical) and with light
# and darkness. Both heroes take every hit and can't die.
#   Gustave  armor from three pictos that give no Defense (Powerful Revive, Burning Shots, Staggering Attack), no points in Defense
#   Lune     no pictos, so no armor, and half of the points in Defense
# So physical hits must come out smaller on Gustave, by what the armor says, and whole on Lune, however high the Defense; the other hits whole on Gustave and smaller on Lune, by what Defense says.
# From turn 13 on both have Shell, which must take a fifth off both kinds.
# Then a few turns of the same fight with the menu part on, for the menus alone: the hero's numbers and a picto's card are shown at the left for 14 seconds, made from the game's own menu parts: Armor and Magic Defense have to stand there.
# Three beeps at the end, whatever happens. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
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
$keep = "$dll.before-magic-test"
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
$shellFrom = 13
function New-Scenario($fight) {
    $sc = [ordered]@{
        name = "magic"; save = "e33coop-test/REPEAT"; party = @("Frey", "Lune"); encounter = "SC_LampMaster"; enemy_level = 19
        unlock_jump = $true; expect = @{ battle_end = "any" }; items = @{ CleansingTint = 1 }; show_armor = @{ hero = "Frey"; picto = "CleansingTint"; seconds = 14 }
        close_pause = $true; action_delay_s = 1; combo_auto_success = 0; timeout_s = 560
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 3; break_after = 99
        defense_turns = @(, @("fail")); prep = @{ Lune = @(, @{}) }; actions = @(@{ hero = "Frey"; type = "attack"; combo = @("perfect", "success") }, @{ hero = "Lune"; type = "attack"; combo = @("perfect", "success") })
        statuses = @(0, 2 | ForEach-Object { @{ turn = $shellFrom; unit = "H$_"; buff = "Defense15"; "do" = "add"; stacks = 1; turns = 40 } })   # Lune stands on 0, Gustave on 2
        done = @{ Lune = 10 }; max_turns = 42; launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platesui=1", "-e33platescard=3")
    }
    if ($fight -eq "menus") { $sc.done = @{ Lune = 1 }; $sc.max_turns = 14; $sc.timeout_s = 180 }
    else { $sc.Remove("show_armor"); $sc.launch_args += "-e33armormenu=0" }
    $sc.builds = @{
        Frey = @{ level = 20; weapon = 10; attributes = "damage"; pictos = @("ReviveWithPower", "FreeAimBurnShot", "SimpleBreaker"); picto_level = 7 }
        Lune = @{ level = 20; weapon = 10; attributes = "tank"; pictos = @(); picto_level = 1 }
    }
    $sc
}
# Share of a hit that came out, of what it would have been without any protection. The game's own factors besides: 1.5 for a critical hit, 1.25 when the Lampmaster is Powerful or the hero Defenseless (its sword and its spells do that).
function Get-Share($d) {
    $x = [double]$d.dealt / [double]$d.power
    if ($d.critical) { $x /= 1.5 }
    if ("$($d.by_statuses)" -match "Powerful") { $x /= 1.25 }
    if ("$($d.statuses)" -match "Defenseless") { $x /= 1.25 }
    $x
}
function Show-Hits($ev) {
    $all = @(& $ev '"ev":"(tr_action_fallback|armor_hero|armor_hit|armor_error|tr_status|dt_build|armor_menu_[a-z]+)"')
    foreach ($f in @($all | Where-Object { $_.ev -eq "tr_action_fallback" })) { Write-Host "      COULD NOT do $($f.data.secondary): $($f.data.why)" }
    $name = @{ Frey = "Gustave"; Lune = "Lune" }
    $has = @{}
    foreach ($h in @($all | Where-Object { $_.ev -eq "armor_hero" })) { $has[$h.data.hero] = $h.data; Write-Host "      $($name[$h.data.hero]): armor $($h.data.armor), Defense $([math]::Round($h.data.defense)) ($(if ($h.data.pictos) { $h.data.pictos } else { 'no pictos' }))" }
    Say ($has.Frey -and $has.Lune -and $has.Frey.armor -eq 300 -and $has.Lune.armor -eq 0 -and $has.Lune.defense -gt $has.Frey.defense + 30) "Gustave has armor (300 wanted) and little Defense, Lune no armor and much Defense"
    $hits = @($all | Where-Object { $_.ev -eq "armor_hit" -and -not $_.data.enemy -and $_.data.landed -and $_.data.power -gt 0 -and -not $_.data.shield })
    foreach ($who in "Frey", "Lune") { foreach ($phys in $true, $false) {
        $part = @{}
        foreach ($shell in $false, $true) {
            $of = @($hits | Where-Object { $_.data.on -eq $who -and ($_.data.element -eq 1) -eq $phys -and ("$($_.data.statuses)" -match "Defense15") -eq $shell })
            $what = "$($name[$who]), $(if ($phys) { 'physical' } else { 'magic' })$(if ($shell) { ', with Shell' })"
            if (-not $of.Count) { Say $false "$($what): no such hit came"; continue }
            $wrong = 0
            foreach ($h in $of) {
                $d = $h.data
                $want = $(if ($phys) { if ($d.armor) { 1 - $d.armor / ($d.armor + 0.25 * $d.power) } else { 1 } } else { $d.attack / ($d.attack + 2 * $d.defense) }) * $(if ($shell) { 0.8 } else { 1 })
                if ([math]::Abs((Get-Share $d) / $want - 1) -gt 0.03) { $wrong++; if ($wrong -le 2) { Write-Host "      turn $($h.turn): $($d.dealt) of $([math]::Round($d.power)) came through, $([math]::Round($d.power * $want)) expected (armor $($d.armor), Defense $($d.defense), critical $($d.critical), on the hero: $($d.statuses), on the enemy: $($d.by_statuses))" } }
            }
            $share = ($of | ForEach-Object { Get-Share $_.data } | Measure-Object -Average).Average
            $part[$shell] = $share
            Say (-not $wrong) "$($what): $($of.Count) hits, $([math]::Round(100 * $share))% of the damage came through$(if ($wrong) { ", $wrong not as expected" })"
        }
        if (-not $part.ContainsKey($false)) { continue }
        $whole = ($who -eq "Lune") -eq $phys   # Lune's Defense must do nothing against physical hits, Gustave's armor nothing against magic
        if ($whole) { Say ($part[$false] -gt $(if ($phys) { 0.97 } else { 0.85 })) "   $(if ($phys) { "Lune's high Defense did nothing against physical hits" } else { "Gustave's armor did nothing against magic" })" }
        else { Say ($part[$false] -lt 0.9) "   $(if ($phys) { "Gustave's armor held physical hits back" } else { "Lune's Magic Defense held magic back" })" }
    } }
    Say (-not @($all | Where-Object { $_.ev -eq "armor_error" }).Count) "problems reported by the mod: $(@($all | Where-Object { $_.ev -eq 'armor_error' }).Count)"
}
function Show-Menus($ev) {
    $all = @(& $ev '"ev":"(armor_error|armor_menu_[a-z]+|ue_no_object_field)"')
    foreach ($f in @($all | Where-Object { $_.ev -eq "armor_menu_fault" })) { Say $false "a fault in the menu part, caught: $($f.data.at)" }
    $page = @($all | Where-Object { $_.ev -eq "armor_menu_attributes" })
    # Only when the game happened to fill that page: this run doesn't open it.
    if ($page.Count) { Say ($page[-1].data.shows -eq "Magic Defense") "the page for attribute points shows: $(if ($page) { $page[-1].data.shows } else { 'nothing' })" }
    $hero = @($all | Where-Object { $_.ev -eq "armor_menu_hero" }); $card = @($all | Where-Object { $_.ev -eq "armor_menu_picto" })
    foreach ($h in @($all | Where-Object { $_.ev -eq "armor_menu_hook" -and -not $_.data.ok })) { Write-Host "      the game has no $($h.data.function) in $($h.data.class)" }
    Say ($hero.Count -and $hero[-1].data.shows -match "^Magic Defense \d+, Armor 300$") "the hero's numbers show: $(if ($hero) { $hero[-1].data.shows } else { 'nothing' })"
    Say ($card.Count -and $card[-1].data.shows -match "Magic Defense \d+" -and $card[-1].data.shows -match "Armor \d+") "the picto's card shows: $(if ($card) { "$($card[-1].data.picto): $($card[-1].data.shows)" } else { 'nothing' })"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-magic")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($fight in "fight", "menus") {
        $dir = Join-Path $batch $fight
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario (New-Scenario $fight)
        $limit = $(if ($fight -eq "menus") { 240 } else { 600 })
        if ($fight -eq "fight") { Write-Host "1 of 2: armor, Magic Defense and Shell in a fight, hands off. About 7 minutes." }
        else { Write-Host "2 of 2: the menus, hands off. About 2 minutes, then three beeps." }
        $t0 = Start-Game $SteamExe $scenario $dir $Win64 $Saves
        if (-not $t0) { Write-Host "   BAD the game never came up in this fight"; continue }
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            # After a crash the game stays open behind its error window: nothing more comes, so don't wait out the limit.
            if (@(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }).Count) { Write-Host "   the game crashed, closing it."; Start-Sleep 5; Stop-Process -Name $proc -Force -ErrorAction SilentlyContinue; Start-Sleep 3; break }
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
        if ($fight -eq "menus") { Show-Menus $ev } else { Show-Hits $ev }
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
