# Runs landed-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: a valid scenario, a good run has no BAD line, seven planted faults are reported, the installed build comes back.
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
if ($sc.enemy_hp -isnot [array] -or $sc.actions -isnot [array] -or $sc.add_heroes -isnot [array] -or $sc.prep.start.defend.all -isnot [array] -or "$($sc.prep.start.defend.all)" -ne "fail") { exit 1 }
# A lineup that the game doesn't have gives a fight without enemies (shock's first run, build 210).
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
$rules = $(if ($spoil) { "landed off;landed 3 1 1 50 20" } else { "shock on;landed on;landed 3 1 1 50 20;extra x y" })
Add "balance_rules" 0 ('{"rules":"' + $rules + '","unreadable":""}')
function Attack($turn, $effect, $hit, $aimed) { Add "landed_attack" $turn ('{"by":"X","spot":0,"effect":"' + $effect + '","aimed":' + $aimed + ',"hit":' + $hit + ',"whole":true,"taken":80,"alive":true}') }
Attack 2 "leech" 1 1; if (-not $spoil) { Add "landed_leech" 2 '{"ally":"V","spot":1,"before":34,"after":68,"max":68,"ok":true}' }
Add "skill_ap" 4 ('{"unit":"L","before":5,"after":' + $(if ($spoil) { 5 } else { 4 }) + '}'); Attack 4 "take_ap" 1 1
Attack 5 "heal_ally" 1 1; if (-not $spoil) { Add "landed_heal" 5 '{"ally":"P","spot":0,"before":350,"after":496,"max":731,"ok":true}' }
Attack 6 "shell" 4 4; Add "landed_shell" 6 ('{"enemy":"P","spot":0,"before":0,"after":' + $(if ($spoil) { 1 } else { 3 }) + ',"ok":true,"err":""}')
Add "tr_buffs" 7 ('{"enemy":"SM_Portier","spot":0,"buffs":"BP_BattleBuff_Defense15_C:1:' + $(if ($spoil) { 2 } else { 3 }) + '","skips":0}')
Attack 9 "shell" 0 4
Attack 12 "ally_shields" 1 1
foreach ($n in 1..3) { Add "landed_shield" 12 ('{"enemy":"E","spot":' + $n + ',"before":0,"after":1,"ok":' + $(if ($spoil) { "false" } else { "true" }) + '}') }
Add "landed_ward_waits" 13 '{"effect":"ward_ally","spot":3}'
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"everything planned was played"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SPOIL = $spoil; $work = Join-Path $root "work$spoil"
        & (Join-Path $PSScriptRoot "landed-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 1) "one fight"
        Check ($(if ($spoil) { $said.Count -eq 7 } else { $said.Count -eq 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem $run -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
