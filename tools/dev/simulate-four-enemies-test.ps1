# Runs four-enemies-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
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
if ($sc.actions -isnot [array] -or $sc.party.Count -ne 2 -or $sc.prep.start.defend.all -isnot [array]) { exit 1 }
# A lineup that the game doesn't have gives a fight without enemies (first run, build 210).
$row = Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') | Select-Object -First 1
if (-not $row) { exit 1 }
$joins = ($row.Line -split '"')[3]   # as in the mod's own list
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
Add "balance_fight" -1 '{"heroes":2,"on":false,"from":"own","rules":"x"}'
Add "balance_lineup" -1 ('{"encounter":"' + $sc.encounter + '","regular":1,"extra":"' + $(if (-not $spoil) { $joins }) + '"}')
$foes = @("SM_Portier"); if ($spoil) { $foes += "SM_Lancelier" } else { $foes += $joins -split " " }
$n = 0
foreach ($f in $foes) {
    Add "balance_enemy" -1 ('{"enemy":"' + $f + '","level":3,"changed":' + $(if ($spoil) { "true" } else { "false" }) + ',"hp_game":232,"hp":' + $(if ($spoil) { 244 } else { 232 }) + ',"attack":81,"speed":221}')
    if ($n) { Add "balance_extra" -1 ('{"enemy":"' + $f + '","spot":' + $n + ',"added":true,"class":"X"}') }
    $n++
}
if (-not $spoil) { Add "armor_plates" 0 '{"enemy":"SM_Portier","spot":0,"plates":2,"max_hp":696}' } else { Add "balance_error" -1 '{"enemy":"X","what":"no free place"}' }
$n = 0; $state = '{"enemies":[' + (@($foes | ForEach-Object { '{"name":"' + $_ + '","spot":' + $n + '}'; $n++ }) -join ",") + ']}'
$t = 0
foreach ($f in $foes + "Frey") { $t++; Add "tr_turn" $t ('{"actor":"' + $f + '","player":' + $(if ($f -eq "Frey") { "true" } else { "false" }) + ',"state":' + $state + '}') }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"fail","reason":"everything planned was played"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SPOIL = $spoil; $work = Join-Path $root "work$spoil"
        & (Join-Path $PSScriptRoot "four-enemies-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 1) "fights"
        Check ($said.Count -eq $(if ($spoil) { 7 } else { 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
