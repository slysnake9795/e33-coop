# Wards, see docs/DECISIONS.md D69. One fight by itself, one launch: Gustave and Lune against the Eveque of the story (one Ward, three plates), until Lune has had 7 turns, 34 turns at most.
# The heroes take every hit and can't die, the Eveque can't either. Gustave only does the physical combo, which must not touch the Ward. Lune:
#   turn 1, 2   Electrify, its hits critical for sure: no Shock while the Ward is up, then it breaks, and the hits after that give Shock
#   turn 3      Ice Lance: frost, now that the Ward is gone
#   turn 4      the Eveque is one stack short: Overloaded. When that is over, the Ward comes back
#   turn 5, 6   Electrify on the new Ward
#   turn 7      the test freezes the Eveque: when it comes out of the ice, the Ward comes back again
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
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-ward-test"
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in $dll, $new, (Join-Path $Build "$pics\ward_up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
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
    $elec = Skill "Lune" "Electrify"; $ice = Skill "Lune" "IceGust"
    $sc = [ordered]@{
        name = "ward"; save = "e33coop-test/REPEAT"; party = @("Frey", "Lune"); encounter = "SM_Eveque_ShieldTutorial*1"; enemy_level = 3
        unlock_jump = $true; expect = @{ battle_end = "any" }; builds = @{}; learn = @(, (Asset "Lune" "Electrify"))
        close_pause = $true; action_delay_s = 1.5; combo_auto_success = 0; timeout_s = 560; hero_ap = 9
        immortal_heroes = $true; hero_hp = 99999; heal_enemies = $true; enemy_hp_x = 1; break_after = 99
        defense_turns = @(, @("fail")); sure_crits = @(, "Electrify")
        prep = @{ Lune = @(@{}, @{}, @{}, @{ shock = @(, "E0") }, @{}, @{}, @{ freeze = @(, "E0") }) }
        actions = @((Skill "Frey" "Combo1_Gustave"), $elec, $elec, $ice, $elec, $elec, $elec, $elec)
        done = @{ Lune = 7 }; max_turns = 34; launch_args = @("-e33solo=1", "-e33updates=off", "-e33rules=extra=off", "-e33platesui=1", "-e33platescard=3")
    }
    foreach ($h in $sc.party) { $sc.builds[$h] = @{ level = 4; weapon = 2; attributes = "mixed"; pictos = @(); picto_level = 1 } }
    $sc
}
# Each turn in a line, then the answers.
function Show-Ward($ev) {
    $all = @(& $ev '"ev":"(tr_turn|tr_action_fallback|balance_rules|armor_plates|ward_[a-z_]+|plates_picture_error|frost_(warded|gain|frozen|out)|shock_(warded|gain|overload|overload_gone))"')
    $up = $null; $early = 0; $late = 0
    foreach ($e in $all) {
        $d = $e.data
        $line = switch ($e.ev) {
            "tr_turn" { "turn $($e.turn): $($d.actor)" }
            "tr_action_fallback" { "   COULD NOT do $($d.secondary): $($d.why)" }
            "ward_unit" { $up = $d.wards -gt 0; "   $($d.enemy): $($d.wards) Ward(s) of $($d.strong)" }
            "ward_hit" { $up = $d.left -gt 0; "   hit of element $($d.element) took $([math]::Round($d.lost)): Wards $($d.left_before) -> $($d.left), worn $($d.worn_before) -> $($d.worn) of $($d.strong)" }
            "ward_back" { $up = $true; "   A WARD IS BACK after $($d.why): $($d.left) of $($d.start)" }
            "ward_from_host" { "   Wards CORRECTED by the host" }
            "shock_warded" { if (-not $up) { $late++ }; "   no Shock, the Ward is up" }
            "frost_warded" { if (-not $up) { $late++ }; "   no frost, the Ward is up" }
            "shock_gain" { if ($up) { $early++ }; "   +$($d.got) Shock: $($d.stacks) of $($d.needs)" }
            "frost_gain" { if ($up) { $early++ }; "   +$($d.got) frost: $($d.frost) of $($d.needs)" }
            "shock_overload" { "   OVERLOADED" }
            "shock_overload_gone" { "   Overloaded is over" }
            "frost_frozen" { "   FROZEN" }
            "frost_out" { "   out of the ice" }
        }
        if ($line) { Write-Host "      $line" }
    }
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    $unit = @(& $of "ward_unit"); Say ($unit.Count -eq 1 -and $unit[0].data.enemy -eq "SM_Boss_Eveque_ShieldTutorial" -and $unit[0].data.wards -eq 1 -and $unit[0].data.strong -eq 81) "Wards at the start: $(@($unit | ForEach-Object { "$($_.data.enemy) $($_.data.wards) of $($_.data.strong)" }) -join ', ')"
    $plates = @(& $of "armor_plates"); Say ($plates.Count -eq 1 -and $plates[0].data.plates -eq 3) "plates beside it: $(@($plates | ForEach-Object { $_.data.plates }) -join ', ')"
    $hit = @(& $of "ward_hit"); $phys = @($hit | Where-Object { $_.data.element -le 1 }); $elem = @($hit | Where-Object { $_.data.element -gt 1 })
    Say ($phys.Count -and -not @($phys | Where-Object { $_.data.left -ne $_.data.left_before -or $_.data.worn -ne $_.data.worn_before }).Count) "physical hits that left the Ward alone: $($phys.Count)"
    Say ($elem.Count) "elemental hits on a Ward: $($elem.Count)"
    Say (@($elem | Where-Object { $_.data.broke }).Count) "Wards broken: $(@($elem | Where-Object { $_.data.broke }).Count)"
    $held = @(& $of "shock_warded").Count + @(& $of "frost_warded").Count; Say ($held) "hits whose frost or Shock the Ward kept off: $held"
    Say (-not $early) "frost or Shock in spite of a Ward: $early"
    Say (-not $late) "frost or Shock kept off without a Ward: $late"
    $frost = @(& $of "frost_gain"); $shock = @(& $of "shock_gain"); Say ($frost.Count -and $shock.Count) "once it was gone: frost $($frost.Count) times, Shock $($shock.Count) times"
    $back = @(& $of "ward_back"); foreach ($w in "overload", "freeze") { Say (@($back | Where-Object { $_.data.why -eq $w }).Count) "a Ward came back after $($w): $(@($back | Where-Object { $_.data.why -eq $w }).Count)" }
    $ui = @(& $of "ward_ui"); $wrong = @($ui | Where-Object { $_.data.drawn -ne $_.data.wanted })
    Say ($ui.Count -and -not $wrong.Count) "drawn at the health bar: $($ui.Count) times, $($wrong.Count) times with a picture missing"
    Say (@($ui | Where-Object { $_.data.look -gt 0 }).Count -and @($ui | Where-Object { $_.data.bursting }).Count) "seen worn $(@($ui | Where-Object { $_.data.look -gt 0 }).Count) times, shattering $(@($ui | Where-Object { $_.data.bursting }).Count) times"
    Say (-not @(& $of "ward_from_host").Count) "Wards the host had to correct: $(@(& $of "ward_from_host").Count)"
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-ward")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    $dir = Join-Path $batch "fight"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $scenario = Join-Path $dir "scenario.json"
    Save-Json $scenario (New-Scenario)
    $limit = 600
    Write-Host "One fight by itself, hands off. About 4 minutes, three beeps when it is over."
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
    if (Test-Path $res) { $r = Get-Content $res -Raw | ConvertFrom-Json; Say ($r.status -ne "fail" -or $r.reason -eq "everything planned was played") "ended: $($r.reason)" }
    else {
        $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
    }
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
    if (-not $log) { throw "the game left no log" }
    $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    Show-Ward $ev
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
