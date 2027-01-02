# Runs last-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: a valid scenario, a good run has no BAD line, planted faults are reported, the installed build comes back.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test") | Out-Null
$files = "$rel\main.dll", "ue4ss\UE4SS.dll", "dwmapi.dll"
foreach ($f in $files) { Set-Content (Join-Path $win64 $f) "installed"; Set-Content (Join-Path $build $f) "test" }
New-Item -ItemType Directory -Force (Join-Path $build "ue4ss\Mods\E33Coop\plates") | Out-Null; Set-Content (Join-Path $build "ue4ss\Mods\E33Coop\plates\up.png") "x"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
# What ConvertTo-Json of PowerShell 5.1 likes to spoil: lists with one entry, and lists with none.
if ($sc.defense_turns -isnot [array] -or $sc.defense_turns[0] -isnot [array] -or $sc.party.Count -ne 2 -or $sc.actions.Count -ne 2 -or $sc.lune_stains -isnot [array] -or $sc.lune_stains[0] -isnot [array] -or $sc.lune_stains[0][0] -ne 3) { exit 1 }
if ($sc.builds.Frey.pictos.Count -ne 3 -or $sc.builds.Lune.pictos -isnot [array]) { exit 1 }
foreach ($f in $env:GAMEFILES -split ";") { if ((Get-Content $f) -ne "test") { exit 1 } }   # all three files of the build are in the game
$row = Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') | Select-Object -First 1
if (-not $row) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += (@{ ev = $ev; turn = $turn; data = $data } | ConvertTo-Json -Compress -Depth 6) }
$foes = @("GO_Cruler", "GO_Luster"); if (-not $spoil) { $foes += ($row.Line -split '"')[3] -split " " }
Add "armor_plates" 0 @{ enemy = "GO_Cruler"; spot = 0; plates = $(if ($spoil) { 1 } else { 2 }) }
if (-not $spoil) { Add "ward_unit" 0 @{ enemy = "GO_Luster"; spot = 1; wards = 1 } }
Add "armor_hero" 0 @{ hero = "Frey"; armor = $(if ($spoil) { 0 } else { 90 }) }
Add "tr_turn" 1 @{ actor = "Lune"; player = $true; state = @{ enemies = @($foes | ForEach-Object { @{ name = $_ } }) } }
Add "hook_error" 1 @{ what = "harmless" }
if ($spoil) { Add "armor_menu_fault" 1 @{ at = "picto card" } } else { Add "armor_hit" 2 @{ enemy = $false; landed = $true }; Add "hs_stain_ap" 3 @{ hero = "Lune" } }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"fail","reason":"everything planned was played"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
$env:GAMEFILES = @($files | ForEach-Object { Join-Path $win64 $_ }) -join ";"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SPOIL = $spoil; $work = Join-Path $root "work$spoil"
        & (Join-Path $PSScriptRoot "last-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 1) "one launch"
        Check ($said.Count -eq $(if ($spoil) { 7 } else { 0 })) "BAD lines: $($said.Count)"
        Check (-not @($files | Where-Object { (Get-Content (Join-Path $win64 $_)) -ne "installed" }).Count -and -not @(Get-ChildItem $win64 -Recurse -Filter "*.before-last-test").Count) "installed files back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
