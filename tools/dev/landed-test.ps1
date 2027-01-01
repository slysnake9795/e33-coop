# What the enemies of Spring Meadows gain when their attack lands, see docs/DECISIONS.md D63. One fight by itself, one launch, about four minutes.
# Portier, Lancelier, Volester and Abbest at level 4 against four heroes who only skip their turns. In turn everybody is hit, only Gustave, and nobody (all dodge),
# so that the effects are seen growing, and not coming at all. The enemies stay at half health, so that there is something to heal.
# Which attack an enemy picks is up to the game: what it didn't use is listed as "not seen".
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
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
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-landed-test"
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
function New-Scenario {
    [ordered]@{
        name = "landed"; save = "e33coop-test/REPEAT"; add_heroes = @("Maelle", "Sciel"); party = @("Frey", "Lune", "Maelle", "Sciel"); encounter = "SM_Portier*1Lancelier*1Volester*1"; enemy_level = 4
        expect = @{ battle_end = "any" }; close_pause = $true; action_delay_s = 0.5; timeout_s = 560; hero_ap = 5
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 1; enemy_hp = @(, @{ turn = 1; pct = 50; enemy = "EnemyBattle" }); break_after = 99
        actions = @(, @{ type = "skip" })
        prep = @{ start = @{ defend = @{ Frey = @("fail", "fail", "dodge"); all = @("fail", "dodge", "dodge") } } }
        done = @{ Frey = 7 }; max_turns = 80; launch_args = @("-e33solo=1", "-e33updates=off", "-e33platescard=3")
    }
}
# Each attack in a line, then the answers.
function Show-Landed($ev) {
    $all = @(& $ev '"ev":"(balance_rules|balance_extra|landed_[a-z_]+|skill_ap|tr_buffs|tr_turn)"')
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "landed_attack" { "turn $($e.turn): $($d.by), $($d.effect), hit $($d.hit) of $($d.aimed)" }
            "landed_shell" { "   Shell, turns: $($d.after)" }
            "landed_shield" { "   shield for $($d.enemy): $($d.before) -> $($d.after)" }
            "landed_leech" { "   heals itself: $([math]::Round($d.before)) -> $([math]::Round($d.after)) of $([math]::Round($d.max))" }
            "landed_heal" { "   heals $($d.ally): $([math]::Round($d.before)) -> $([math]::Round($d.after)) of $([math]::Round($d.max))" }
            "skill_ap" { "   turn $($e.turn): AP of $($d.unit) $($d.before) -> $($d.after)" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $rules = @(& $of "balance_rules"); Say ($rules.Count -and "$($rules[0].data.rules)" -match 'landed on;landed 3 1 1 50 20') "effects are on: $([regex]::Match("$($rules[0].data.rules)", 'landed on;landed [\d. ]+').Value)"
    $hits = @(& $of "landed_attack"); Say ($hits.Count) "attacks with an effect: $($hits.Count)"
    # The effect's own line comes in the same turn, right after the attack. Nothing landed: no such line.
    $one = { param($name, $line, $good)
        $with = @($hits | Where-Object { $_.data.effect -eq $name -and $_.data.hit -gt 0 -and $_.data.alive })
        $none = @($hits | Where-Object { $_.data.effect -eq $name -and $_.data.hit -eq 0 })
        $wrong = 0
        foreach ($h in $with) { $got = @($all | Where-Object { $_.ev -eq $line -and $_.turn -eq $h.turn }); if (-not $got.Count -or -not (& $good $h $got)) { $wrong++ } }
        foreach ($h in $none) { if (@($all | Where-Object { $_.ev -eq $line -and $_.turn -eq $h.turn }).Count) { $wrong++ } }
        if (-not $with.Count) { Write-Host "   --  ${name}: not seen landing this time" } else { Say (-not $wrong) "${name}: landed $($with.Count), dodged $($none.Count), wrong: $wrong" }
    }
    & $one "shell" "landed_shell" { param($h, $got) $got[0].data.after -ge $(if ($h.data.hit -eq 1) { 1 } elseif ($h.data.hit -ge $h.data.aimed) { 3 } else { 2 }) -and $got[0].data.ok }
    & $one "ally_shields" "landed_shield" { param($h, $got) -not @($got | Where-Object { -not $_.data.ok }).Count }
    & $one "take_ap" "skill_ap" { param($h, $got) $got[0].data.before - $got[0].data.after -eq 1 }
    & $one "leech" "landed_leech" { param($h, $got) $got[0].data.ok }
    & $one "heal_ally" "landed_heal" { param($h, $got) $got[0].data.ok }
    # Shell for so many turns is still there, with that number, when the next turn begins.
    $buffs = @(& $of "tr_buffs"); $gone = 0; $shells = @(& $of "landed_shell")
    foreach ($x in $shells) {
        $n = @($buffs | Where-Object { $_.turn -eq $x.turn + 1 -and $_.data.spot -eq $x.data.spot })
        if (-not $n.Count -or "$($n[0].data.buffs)" -notmatch "Defense15_C:\d+:$($x.data.after)(\D|$)") { $gone++ }
    }
    if ($shells.Count) { Say (-not $gone) "Shell there at the next turn: $($shells.Count), missing: $gone" }
    Write-Host "   attacks that will give a Ward later: $(@(& $of "landed_ward_waits").Count)"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-landed")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    $dir = Join-Path $batch "first"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $scenario = Join-Path $dir "scenario.json"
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
        if (((Get-Date) - $shot).TotalSeconds -ge 2) { Save-Picture $dir; $shot = Get-Date }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep $SettleSec
    $res = Join-Path $dir "result.json"
    if (Test-Path $res) { $r = Get-Content $res -Raw | ConvertFrom-Json; Say ($r.status -ne "fail") "ended: $($r.reason)" }
    else {
        $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
    }
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
    if (-not $log) { throw "the game left no log" }
    $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    Show-Landed $ev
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
