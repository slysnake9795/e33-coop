# Runs magic-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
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
# What ConvertTo-Json of PowerShell 5.1 likes to spoil: lists with one entry, and lists with none.
if ($sc.statuses -isnot [array] -or $sc.statuses.Count -ne 2 -or $sc.defense_turns[0] -isnot [array] -or $sc.party.Count -ne 2 -or $sc.actions.Count -ne 2) { exit 1 }
$menus = $null -ne $sc.show_armor
if ($sc.builds.Frey.pictos.Count -ne 3 -or $sc.builds.Lune.pictos -isnot [array] -or $menus -eq ($sc.launch_args -contains "-e33armormenu=0")) { exit 1 }
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { exit 1 }
$spoil = $env:SPOIL
$l = @()
function Add($ev, $turn, $data) { $script:l += (@{ ev = $ev; turn = $turn; data = $data } | ConvertTo-Json -Compress) }
$armor = @{ Frey = 300; Lune = 0 }; $defense = @{ Frey = 20; Lune = 90 }
if ($menus) {
if ($spoil) { Add "armor_menu_fault" 1 @{ at = "attribute page" } } else { Add "armor_menu_attributes" 1 @{ shows = "Magic Defense" } }
Add "armor_menu_picto" 2 @{ picto = "Cleansing Tint"; shows = "Magic Defense 5, Armor 15" }
Add "armor_menu_hero" 2 @{ shows = $(if ($spoil) { "Defense 20, " } else { "Magic Defense 20, Armor 300" }) }
} else {
foreach ($h in "Frey", "Lune") { Add "armor_hero" 1 @{ hero = $h; armor = $armor[$h]; defense = $defense[$h]; pictos = "" } }
foreach ($t in 4, 5, 15, 16) { foreach ($h in "Frey", "Lune") { foreach ($element in 1, 6) { foreach ($extra in "", "crit", "Defenseless") {
    $power = 700; $shell = $t -gt 12
    # Like the game: every protection is a share of its own. The fault: Defense holds back physical hits too, as in the game without the mod.
    $through = $(if ($element -eq 1) { $(if ($armor[$h]) { 1 - $armor[$h] / ($armor[$h] + 175) } else { 1 }) } else { 700 / (700 + 2 * $defense[$h]) })
    if ($spoil -and $element -eq 1) { $through = 700 / (700 + 2 * $defense[$h]) }
    $dealt = $power * $through * $(if ($shell) { 0.8 } else { 1 }) * $(if ($extra -eq "crit") { 1.5 } elseif ($extra) { 1.25 } else { 1 })
    $on = @($(if ($shell) { "Defense15_C" }), $(if ($extra -eq "Defenseless") { "Defenseless_C" }) | Where-Object { $_ }) -join " "
    Add "armor_hit" $t @{ enemy = $false; landed = $true; on = $h; element = $element; power = $power; attack = 700; defense = $defense[$h]; armor = $armor[$h]; dealt = [math]::Floor($dealt); critical = ($extra -eq "crit"); shield = 0; statuses = $on; by_statuses = "" }
} } } }
}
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
        & (Join-Path $PSScriptRoot "magic-test.ps1") -Build $build -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 2) "two launches"
        # Planted: physical hits on both heroes, with and without Shell (4), armor and high Defense not told apart (2), the menus (3).
        Check ($said.Count -eq $(if ($spoil) { 9 } else { 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem (Join-Path $root "work*") -Recurse -Filter scenario.json) { Write-Host "SCENARIO $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
