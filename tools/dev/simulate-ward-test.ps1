# Runs ward-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: a valid scenario, a good run has no BAD line, planted faults are reported, the installed build comes back.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test") | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
New-Item -ItemType Directory -Force (Join-Path $build "ue4ss\Mods\E33Coop\plates") | Out-Null; Set-Content (Join-Path $build "ue4ss\Mods\E33Coop\plates\ward_up.png") "x"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
# What ConvertTo-Json of PowerShell 5.1 likes to spoil: lists with one entry.
$burn = $sc.name -eq "ward_burn"; $act1 = -not $burn -and $sc.name -ne "ward"
if ($sc.sure_crits -isnot [array] -or $sc.defense_turns[0] -isnot [array] -or $sc.learn -isnot [array] -or $sc.party.Count -ne 2 -or $sc.actions.Count -ne $(if ($act1) { 5 } elseif ($burn) { 4 } else { 8 })) { exit 1 }
if ($burn -and ($sc.prep.Lune.Count -ne 2 -or $sc.prep.Lune[1].freeze -isnot [array] -or $sc.prep.Lune[1].statuses -isnot [array])) { exit 1 }
if (-not $act1 -and -not $burn -and ($sc.prep.Lune.Count -ne 7 -or $sc.prep.Lune[3].shock -isnot [array] -or $sc.prep.Lune[6].freeze -isnot [array])) { exit 1 }
# A lineup that the game doesn't have gives a fight without enemies (first run, build 210).
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
if ($burn) {
    $state = { param($t, $n) Add "tr_buffs" $t ('{"spot":0,"buffs":"' + $(if ($n) { "BP_BattleBuff_Burn_C:$($n):4" }) + '"}'); Add "tr_turn" $t '{"actor":"A"}' }
    $no = '{"spot":0,"stacks":3,"rolled":true,"taken_off":' + $(if ($spoil) { "true" } else { "false" }) + ',"has":0}'
    & $state 1 0; Add "ward_unit" 1 '{"enemy":"SM_Boss_Eveque_ShieldTutorial","wards":1,"strong":81}'
    Add "ward_hit" 1 '{"element":2,"lost":90,"strong":81,"left_before":1,"worn_before":0,"left":0,"worn":0,"broke":1}'; Add $(if ($spoil) { "ward_burn_gain" } else { "burn_warded" }) 1 $no
    & $state 2 0; Add "ward_burn_gain" 2 '{"spot":0,"stacks":4}'; Add "frost_frozen" 2 '{}'; Add "frozen_still" 2 '{"who":"A","still":true}'
    if (-not $spoil) { Add "ward_back" 2 '{"why":"freeze","left":1,"start":1}' }; Add "burn_warded" 2 $no
    Add "frozen_still" 2 ('{"who":"A","still":false,"speed":' + $(if ($spoil) { 0 } else { 1 }) + '}')
    & $state 3 $(if ($spoil) { 0 } else { 4 }); Add "coop_enemy_hit" 3 '{"spot":2}'
    if (-not $spoil) { & $state 4 4 }
} elseif ($act1) {
    $foes = @{ ward_lusters = "GO_Cruler 2 0,GO_Luster 0 1,GO_Bruler 1 0"; ward_cultists = "SC_CultistDualSword 1 1,SC_CultistHeavy 3 1"; ward_lampmaster = "SC_LampMaster 4 3" }[$sc.name] -split ","
    Add "tr_turn" 1 ('{"actor":"A","state":{"enemies":[' + (@($foes | ForEach-Object { 1 }) -join ",") + ']}}')
    foreach ($f in $foes) {
        $who, $p, $w = $f -split " "; if ($spoil) { $w = [int]$w + 1 }
        if ([int]$p) { Add "armor_plates" 1 ('{"enemy":"' + $who + '","plates":' + $p + '}'); Add "plates_ui" 1 ('{"start":' + $p + ',"pictures":1,"wanted":1}') }
        if ([int]$w) { Add "ward_unit" 1 ('{"enemy":"' + $who + '","wards":' + $w + ',"strong":273}'); Add "ward_ui" 1 ('{"start":' + $w + ',"drawn":1,"wanted":1}') }
    }
    Add "shock_warded" 2 '{}'; Add "ward_hit" 2 '{"who":"X","spot":1,"element":4,"lost":300,"strong":273,"left_before":1,"worn_before":0,"left":0,"worn":0,"broke":1}'; Add "frost_gain" 3 '{"enemy":true}'
    if ($spoil) { Add "ward_back" 4 '{}' }
} else {
foreach ($t in 1..3) { Add "tr_turn" $t '{"actor":"A","state":{"enemies":[1]}}' }
$hit = { param($element, $lost, $l0, $w0, $l1, $w1, $broke) '{"element":' + $element + ',"lost":' + $lost + ',"strong":81,"left_before":' + $l0 + ',"worn_before":' + $w0 + ',"left":' + $l1 + ',"worn":' + $w1 + ',"broke":' + $broke + '}' }
Add "armor_plates" 1 '{"enemy":"SM_Boss_Eveque_ShieldTutorial","plates":3}'
Add "ward_unit" 1 ('{"enemy":"SM_Boss_Eveque_ShieldTutorial","wards":' + $(if ($spoil) { 2 } else { 1 }) + ',"strong":81}')
Add "ward_ui" 1 '{"left":1,"look":0,"bursting":0,"drawn":1,"wanted":1}'
Add "ward_hit" 1 (& $hit 1 50 1 0 1 $(if ($spoil) { 50 } else { 0 }) 0)
if ($spoil) { Add "frost_gain" 2 '{"got":2,"frost":2,"needs":17}' }
Add "shock_warded" 2 '{"lost":40}'; Add "ward_hit" 2 (& $hit 4 40 1 0 1 40 0)
Add "ward_ui" 2 '{"left":1,"look":2,"bursting":0,"drawn":1,"wanted":1}'
Add "shock_warded" 2 '{"lost":45}'; Add "ward_hit" 2 (& $hit 4 45 1 40 0 0 1)
Add "ward_ui" 2 ('{"left":0,"look":0,"bursting":1,"drawn":' + $(if ($spoil) { 1 } else { 2 }) + ',"wanted":2}')
if ($spoil) { Add "shock_warded" 2 '{"lost":45}' }
Add "shock_gain" 2 '{"got":1,"stacks":1,"needs":10}'; if (-not $spoil) { Add "frost_gain" 3 '{"got":2,"frost":2,"needs":17}' }
Add "ward_back" 3 '{"why":"overload","left":1,"start":1}'; if (-not $spoil) { Add "ward_back" 3 '{"why":"freeze","left":1,"start":1}' } else { Add "ward_from_host" 3 '{}' }
}
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"done"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($case in "eveque", "eveque 1", "act1", "act1 1", "burn", "burn 1") {
        $stage, $spoil = $case.Split(" "); $env:SPOIL = $spoil; $work = Join-Path $root "work-$stage$spoil"
        & (Join-Path $PSScriptRoot "ward-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work -Stage $stage
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq $(if ($stage -eq "act1") { 3 } else { 1 })) "fights"
        Check ($said.Count -eq $(if (-not $spoil) { 0 } elseif ($stage -eq "act1") { 10 } elseif ($stage -eq "burn") { 9 } else { 7 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
