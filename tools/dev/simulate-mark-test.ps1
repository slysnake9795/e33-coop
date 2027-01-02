# Runs mark-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: a valid scenario, a good run has no BAD line, planted faults are reported, the installed build comes back.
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
if ($sc.add_heroes -isnot [array] -or $sc.learn -isnot [array] -or $sc.actions.Count -ne 9 -or $sc.prep.Lune.Count -ne 2) { exit 1 }
foreach ($t in @($sc.prep.Lune) + @($sc.prep.Frey) + @($sc.prep.Maelle)) { if ($t.clear -isnot [array] -or $t.then.defend.all -isnot [array] -or ($t.statuses -and $t.statuses -isnot [array])) { exit 1 } }
# A lineup that the game doesn't have gives a fight without enemies (first run, build 210).
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
function Turn($turn, $hero, $n, $own, $dealt, $mult, $buffs) {
    Add "tr_turn" $turn ('{"actor":"' + $hero + '"}'); Add "tr_buffs" $turn ('{"buffs":"' + $buffs + '"}'); Add "tr_prep" $turn ('{"hero":"' + $hero + '","n":' + $n + '}')
    Add "mark_hit" $turn ('{"by":1,"enemy":0,"own":' + $own + ',"others":' + $(if ($own -eq "true") { "false" } else { "true" }) + ',"marks_before":1,"marks_after":' + $(if (($own -eq "true") -ne [bool]$spoil) { 1 } else { 0 }) + ',"mult":' + $mult + ',"counter":false}')
    Add "tr_hero_hit" $turn ('{"by":"' + $hero + '","dealt":' + $dealt + ',"critical":false}')
}
Turn 1 "Lune" 1 "true" 100 1 ""
Turn 2 "Maelle" 1 "true" 200 2.64 "BP_BattleBuff_Burn_C:3:3"
Add "mark_placed" 3 '{"by":2,"enemy":0,"new":true,"taken":0,"marks":1}'
if (-not $spoil) { Add "mark_hit" 4 '{"by":2,"enemy":0,"own":true,"others":false,"marks_before":1,"marks_after":1,"mult":1,"counter":true}' }
Turn 5 "Lune" 2 "false" $(if ($spoil) { 100 } else { 150 }) 1 "BP_BattleBuff_Marked_C:1:9 BP_BattleBuff_Burn_C:3:2"
if (-not $spoil) { Add "hs_mark_ap" 5 '{"ally":"Lune","before":5,"after":6,"ok":true}' } else { Add "mark_left_hidden" 5 '{"calls":1}'; Add "tr_action_fallback" 5 '{"secondary":"X","why":"Y"}' }
Turn 6 "Maelle" 2 "false" $(if ($spoil) { 300 } else { 600 }) 5.28 $(if ($spoil) { "BP_BattleBuff_Burn_C:3:3" } else { "BP_BattleBuff_Burn_C:3:2 BP_BattleBuff_Burn_C:5:3" })
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"done"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SPOIL = $spoil; $work = Join-Path $root "work$spoil"
        & (Join-Path $PSScriptRoot "mark-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 1) "fights"
        Check ($said.Count -eq $(if (-not $spoil) { 0 } else { 9 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
