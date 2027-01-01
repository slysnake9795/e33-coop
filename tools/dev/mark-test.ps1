# Marks are for the others, see docs/DECISIONS.md D73. One fight by itself, one launch, about 2 minutes: Gustave, Lune and Maelle against one Portier, two turns each.
#   Gustave  Marking Shot, then a basic attack on a Mark of his own
#   Lune     Immolation on a Mark of her own (3 Burn, the Mark stays), then on Gustave's (5 Burn, 1.5 times the damage, the Mark goes)
#   Maelle   Percee on a Mark of her own (the Mark stays), then on Gustave's (3 times the damage: twice by the skill, 1.5 times by the Mark)
# Whoever had the last turn is attacked and parries, so that a counterattack meets that hero's own Mark. Nobody can die.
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
$keep = "$dll.before-mark-test"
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

function New-Scenario {
    $mark = { param($by) @{ unit = "E0"; buff = "Marked"; source = $by; stacks = 1; turns = 9 } }
    # Each turn begins with just this Mark, and the enemy then attacks this hero, who parries.
    $turn = { param($hero, $by) $t = @{ clear = @(, "Marked"); then = @{ target = $hero; defend = @{ all = @(, "parry") } } }; if ($by) { $t.statuses = @(, (& $mark $by)) }; if ($hero -eq "Maelle") { $t.stance = 2 }; $t }
    $hit = @{ hero = "Frey"; type = "attack"; combo = @("perfect", "success") }; $imm = Skill "Lune" "Immolation"; $per = Skill "Maelle" "Percee"
    $sc = [ordered]@{
        name = "mark"; save = "e33coop-test/REPEAT"; add_heroes = @(, "Maelle"); party = @("Frey", "Lune", "Maelle"); encounter = "SM_Portier*1"; enemy_level = 3
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}; learn = @(, (Asset "Frey" "MarkingShot"))
        close_pause = $true; action_delay_s = 1; combo_auto_success = 0; timeout_s = 400; hero_ap = 9
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 20; break_after = 99
        prep = @{ Frey = @((& $turn "Frey" ""), (& $turn "Frey" "Frey")); Lune = @((& $turn "Lune" "Lune"), (& $turn "Lune" "Frey")); Maelle = @((& $turn "Maelle" "Maelle"), (& $turn "Maelle" "Frey")) }
        actions = @((Skill "Frey" "MarkingShot_Gustave"), $hit, $hit, $imm, $imm, $imm, $per, $per, $per)
        done = @{ Frey = 2; Lune = 2; Maelle = 2 }; max_turns = 20; launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off")
    }
    foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
    $sc
}
# Each hit on a Marked enemy in a line, then the answers.
function Show-Mark($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_prep|tr_buffs|tr_hero_hit|tr_action_fallback|mark_[a-z_]+|hs_mark_ap)"')
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "tr_action_fallback" { "   COULD NOT do $($d.secondary): $($d.why)" }
            "mark_placed" { "   hero $($d.by) marks enemy $($d.enemy): $(if ($d.new) { 'a new Mark' } else { 'the old one lasts longer' }), taken over $($d.taken), Marks now $($d.marks)" }
            "mark_hit" { "   hero $($d.by) hits$(if ($d.counter) { ' back' }), own Mark $($d.own), other's $($d.others): Marks $($d.marks_before) -> $($d.marks_after), skill x$($d.mult)" }
            "hs_mark_ap" { "   1 AP for $($d.ally): $($d.before) -> $($d.after)" }
        }
        if ($line) { Write-Host "      $line" }
    }
    Say (-not @(& $of "tr_action_fallback").Count) "actions that couldn't be done: $(@(& $of "tr_action_fallback").Count)"
    $hits = @(& $of "mark_hit"); $own = @($hits | Where-Object { $_.data.own -and -not $_.data.others }); $ally = @($hits | Where-Object { $_.data.others })
    $gone = @($own | Where-Object { $_.data.marks_after -ne $_.data.marks_before }); Say ($own.Count -ge 2 -and -not $gone.Count) "hits on an own Mark: $($own.Count), that used it up: $($gone.Count)"
    $back = @($own | Where-Object { $_.data.counter }); Say ($back.Count) "of these, counterattacks: $($back.Count)"
    $left = @($ally | Where-Object { $_.data.marks_after -ge $_.data.marks_before }); Say ($ally.Count -ge 2 -and -not $left.Count) "hits on an ally's Mark: $($ally.Count), that left it on: $($left.Count)"
    Say (@(& $of "hs_mark_ap" | Where-Object { $_.data.ok }).Count) "AP for the ally who used Marking Shot's Mark: $(@(& $of "hs_mark_ap").Count)"
    Say (-not @(& $of "mark_left_hidden").Count) "Marks that stayed hidden: $(@(& $of "mark_left_hidden").Count)"
    $when = { param($hero, $n) $p = @(& $of "tr_prep" | Where-Object { $_.data.hero -eq $hero -and $_.data.n -eq $n }); if ($p.Count) { [int]$p[0].turn } else { -1 } }
    foreach ($x in @("Lune", "Immolation", 1.5), @("Maelle", "Percee", 3)) {
        $d = @(foreach ($n in 1, 2) { $t = & $when $x[0] $n; $h = @(& $of "tr_hero_hit" | Where-Object { $_.turn -eq $t -and $_.data.by -eq $x[0] }); $sum = 0.0; $crit = 0; foreach ($k in $h) { $sum += [double]$k.data.dealt; if ($k.data.critical) { $crit++ } }; @{ crit = $crit; sum = $sum } })
        $text = "$($x[1]): $([math]::Round($d[0].sum)) on an own Mark, $([math]::Round($d[1].sum)) on an ally's (wanted: $($x[2]) times as much)"
        if ($d[0].crit -or $d[1].crit) { Write-Host "   --  $text. Critical hits: $($d[0].crit) and $($d[1].crit), so not comparable" }
        else { Say ($d[0].sum -gt 0 -and [math]::Abs($d[1].sum / [math]::Max($d[0].sum, 1) / $x[2] - 1) -lt 0.06) $text }
    }
    $t1 = & $when "Lune" 1; $t2 = & $when "Lune" 2
    $most = { param($from, $to) $m = 0; foreach ($b in (& $of "tr_buffs")) { if ($b.turn -gt $from -and $b.turn -le $to) { foreach ($k in [regex]::Matches("$($b.data.buffs)", 'Burn_C:(\d+):')) { $m = [math]::Max($m, [int]$k.Groups[1].Value) } } }; $m }
    $b1 = & $most $t1 $t2; $b2 = & $most $t2 999; Say ($b1 -eq 3 -and $b2 -eq 5) "Immolation's Burn: $b1 on an own Mark (wanted 3), $b2 on an ally's (wanted 5)"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-mark")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($fight in "fight") {
        $dir = Join-Path $batch $fight
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario (New-Scenario)
        $limit = 420
        Write-Host "One fight by itself, hands off. About 2 minutes, three beeps when it is over."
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
        Show-Mark $ev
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
