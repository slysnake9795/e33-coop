# Runs armor-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: three launches with valid scenarios, a good run has no BAD line, a difference between the sides, a hit over the limit and a plate taken by another skill are reported, the installed build comes back.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test"), $tools | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
New-Item -ItemType Directory -Force (Join-Path $build "ue4ss\Mods\E33Coop\plates") | Out-Null; Set-Content (Join-Path $build "ue4ss\Mods\E33Coop\plates\up.png") "x"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe", "tools\fakepeer.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$client = $sc.name -like "*client"
$l = @()
$l += '{"ev":"armor_hero","turn":1,"data":{"hero":"Frey","spot":2,"armor":16,"pictos":"RewardingMark 9:7","defense":18,"read":true}}'
$play = $sc.name -like "*play"
$want = @($(if ($sc.encounter -eq "SM_Eveque_ShieldTutorial*1") { "SM_Boss_Eveque_ShieldTutorial 3" } elseif ($sc.encounter -eq "SM_Eveque*1") { "SM_Boss_Eveque $(if ($play) { 3 } else { 10 })" } elseif ($play) { "SM_Portier 2" } else { "SM_Lancelier_Alpha 3", "SM_Portier 2" }))
foreach ($w in $want) { $l += '{"ev":"armor_plates","turn":1,"data":{"enemy":"' + $w.Split(" ")[0] + '","spot":0,"plates":' + $w.Split(" ")[1] + ',"max_hp":6357}}' }
$l += '{"ev":"plates_place","turn":1,"data":{"spot":1,"how":"in the bar","widget":"W","bar":"B"}}'
foreach ($t in 1..9) {
    $lost = $(if ($env:SPOIL -and $client -and $t -eq 4) { 1500 } else { 1059 })
    $l += '{"ev":"tr_turn","turn":' + $t + ',"data":{"actor":"A"}}'
    $l += '{"ev":"armor_reduce","turn":' + $t + ',"data":{"asked":2000,"taken":1059}}'
    $l += '{"ev":"armor_hit","turn":' + $t + ',"data":{"on":"SM_Boss_Eveque","enemy":true,"times":0.715,"lost":' + $lost + ',"allowed":1059,"landed":true,"pierced":true,"bar_before":100,"break_bar":900,"break_max":2300}}'
    $l += '{"ev":"armor_hit","turn":' + $t + ',"data":{"on":"Frey","enemy":false,"armored":true,"times":0.8,"lost":30,"landed":true,"ok":true}}'
}
$l += '{"ev":"armor_hit","turn":7,"data":{"on":"SM_Boss_Eveque","enemy":true,"broken":true,"element":1,"times":1.2,"lost":50,"allowed":2225,"landed":true}}'
foreach ($b in "UnleashCharge 1", "break 1") { $l += '{"ev":"armor_plate_broken","turn":5,"data":{"why":"' + $b.Split(" ")[0] + '","plates":' + $b.Split(" ")[1] + ',"full_charge":' + $(if ($env:SPOIL -and $client) { "false" } else { "true" }) + ',"left":2}}' }
$l += '{"ev":"plates_card","turn":1,"data":{"open":true}}', '{"ev":"coop_pause_local","turn":1,"data":{"paused":true,"in_battle":true}}', '{"ev":"plates_card","turn":1,"data":{"open":false,"why":"test","after_s":6.1}}'
foreach ($w in $want) { $n = $w.Split(" ")[1]; foreach ($p in "0 false", "1 true") { $l += '{"ev":"plates_ui","turn":5,"data":{"start":' + $n + ',"left":2,"broken":' + $p.Split(" ")[1] + ',"falling":' + $p.Split(" ")[0] + ',"pictures":' + $(if ($env:SPOIL -and $client) { 3 } else { 4 }) + ',"wanted":4}}' } }
if ($env:SPOIL -and $client) { $l += '{"ev":"armor_plate_broken","turn":6,"data":{"why":"Immolation","plates":1,"left":1}}' }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
if ($sc.name -like "*host") { Set-Content (Join-Path $dir "recording.jsonl") '{"type": "TurnStart"}' }
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"battle ended"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($run in "meadows", "meadows 1", "eveque", "story") {
        $which, $spoil = $run.Split(" "); $env:SPOIL = $spoil; $work = Join-Path $root "work$which$spoil"
        & (Join-Path $PSScriptRoot "armor-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -NoWait -Work $work -Against $which
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq $(if ($which -eq "story") { 1 } else { 3 })) "all fights"
        Check ($(if ($spoil) { $said.Count -eq 5 } else { $said.Count -eq 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem $run -Recurse -Filter scenario.json) { Write-Host "SCENARIO $($s.Directory.Name) $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
    if ($which -ne "story") { Write-Host "FAKE $(Get-Content (Join-Path $run 'host\fakeclient.json') -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
