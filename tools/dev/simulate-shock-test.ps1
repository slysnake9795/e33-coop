# Runs shock-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks, for all four stages: a valid scenario, a good run has no BAD line, planted faults are reported, the installed build comes back.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test") | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
New-Item -ItemType Directory -Force (Join-Path $build "ue4ss\Mods\E33Coop\plates") | Out-Null; Set-Content (Join-Path $build "ue4ss\Mods\E33Coop\plates\up.png") "x"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
# What ConvertTo-Json of PowerShell 5.1 likes to spoil: lists with one entry.
if ($sc.sure_crits -isnot [array] -or $sc.defense_turns[0] -isnot [array]) { exit 1 }
$gus = $sc.name -eq "shock_gustave"
if ($gus -and ($sc.party -isnot [array] -or $sc.prep.Frey -isnot [array] -or $sc.prep.Frey[0].shock -isnot [array] -or $sc.full_charge.Count -ne 2)) { exit 1 }
$look = $sc.name -eq "shock_look"
if ($look) {   # the list of looks must be there, where the launch options say, with full names
    $at = "$($sc.launch_args | Where-Object { $_ -like '-e33shocklooks=*' })" -replace "^-e33shocklooks=", ""
    $n = @(Get-Content $at | Where-Object { $_ -match '^\+?(skin|surface|effect)\|/Game/[^|]+/(\w+)\.\2(\||$)' }).Count
    if ($n -lt 15 -or $n -ne @(Get-Content $at).Count -or $sc.party.Count -ne 2 -or $sc.prep.Lune -isnot [array] -or $sc.prep.Lune[0].shock.Count -ne 3 -or $sc.prep.Lune[1].shock -isnot [array] -or $sc.lune_stains[1] -isnot [array] -or $sc.actions -isnot [array]) { exit 1 }
}
if (-not $gus -and -not $look -and ($sc.lune_stains.Count -ne 4 -or @($sc.lune_stains | Where-Object { $_ -isnot [array] }).Count -or $sc.learn -isnot [array] -or $sc.pictos.Lune -isnot [array])) { exit 1 }
if ($sc.name -eq "shock_first" -and ($sc.prep.Lune.Count -ne 4 -or $sc.prep.Lune[2].shock -isnot [array] -or $sc.prep.Lune[2].statuses -isnot [array] -or $sc.actions[1].target -ne "enemy:1")) { exit 1 }
# A lineup that the game doesn't have gives a fight without enemies (first run, build 210).
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
Add "balance_rules" 0 '{"rules":"frost on;shock on;shock 1 3 60 1 3 25;overload 10 13 15 3 25 5;extra x y","unreadable":""}'
foreach ($t in 1..9) { Add "tr_turn" $t '{"actor":"A","state":{"enemies":[1,2,3]}}' }
if ($gus) { Add "shock_overcharge" 1 ('{"spot":0,"stacks":12,"needs":13,"conductive":true,"turns":' + $(if ($spoil) { 1 } else { 3 }) + '}') }
else { Add "shock_gain" 1 '{"spot":0,"lost":60,"max_hp":700,"got":3,"stacks":3,"needs":13,"conductive":false}' }
Add "shock_jump" 1 ('{"from":0,"to":1,"lost":60,"share":0.1154,"asked":7,"wanted":7,"took":' + $(if ($spoil) { 60 } else { 7 }) + ',"dead":false,"ok":true}')
if (-not $spoil) { Add "shock_jump" 2 '{"from":0,"to":1,"lost":60,"share":0.1154,"asked":7,"wanted":7,"took":7,"dead":false,"ok":true}' }
if (-not $spoil) { Add "shock_ui" 1 '{"spot":0,"text":"SHOCK 3/13","icon":true}' }
Add "shock_gone" 2 '{"spot":0}'
Add "shock_conductive" 4 '{"spot":1,"turns":3}'
Add "hs_second_stain" 4 ('{"before":"4 4","after":"4","ok":' + $(if ($spoil) { "false" } else { "true" }) + '}')
if (-not $gus) { Add "shock_overload" 7 '{"spot":2,"over":3}' }
if (-not $spoil) { Add "shock_rush" 7 '{}' }
Add "shock_over_hit" 8 ('{"spot":2,"element":2,"final_element":2,"times":' + $(if ($spoil) { 1 } else { 1.25 }) + '}')
Add "pi_burn_crit" 7 '{"extra_damage_before":0,"extra_damage":0.25}'
Add "pi_burn_chance" 7 ('{"before":0,"game":0.25,"now":0,"ok":' + $(if ($spoil) { "false" } else { "true" }) + '}')
if (-not $spoil) { $l += '{"ts":1798765522.5,"ev":"look_show","turn":1,"data":{"number":1,"of":2,"over":false,"words":"Lightning sparks in blue","kind":"effect","name":"x","bodies":4,"bad":""}}' }
if (-not $spoil) { foreach ($o in '"overloaded":false,"conductive":false', '"overloaded":true,"conductive":false', '"overloaded":false,"conductive":true') { Add "shock_look" 1 ('{"who":"SM_Portier","on":true,"dressed":true,' + $o + '}') }; Add "frozen_dress" 1 '{"who":"SM_Portier","colors":1,"made":1,"bad":""}' }
if (-not $spoil) { $l += '{"ts":1798765526.5,"ev":"look_show","turn":1,"data":{"number":2,"of":2,"over":true,"words":"","kind":"","name":"","bodies":0,"bad":""}}' }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"done"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($case in "first", "first 1", "long", "long 1", "gustave", "gustave 1", "look", "look 1") {
        $stage, $spoil = $case.Split(" "); $env:SPOIL = $spoil; $work = Join-Path $root "work-$stage$spoil"
        & (Join-Path $PSScriptRoot "shock-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work -Stage $stage
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 1) "one fight"
        Check ($(if ($spoil) { $said.Count -eq $(switch ($stage) { "first" { 6 } "look" { 5 } default { 4 } }) } else { $said.Count -eq 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work-*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
