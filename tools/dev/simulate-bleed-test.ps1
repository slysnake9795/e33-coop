# Runs bleed-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: five launches with valid scenarios, a good run has no BAD line, four planted faults on the joining side are reported, and the turn that differs, the installed build comes back.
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
$client = $sc.name -like "*client"; $spoil = $env:SPOIL -and $client
$l = @()
function Add($ev, $turn, $data) { $script:l += '{"ev":"' + $ev + '","turn":' + $turn + ',"data":' + $data + '}' }
Add "balance_rules" 0 '{"rules":"boss 25 15 15;bleed on;bleed 10 3 12;harvest 5 30 4 8 30;end_slice 200;twilight_plates 50;extra x y","unreadable":""}'
foreach ($t in 1..9) { Add "tr_turn" $t '{"actor":"A"}' }
Add "hs_break_gift" 1 ('{"hero":"Sciel","want":"' + $(if ($spoil) { "Moon" } else { "Sun" }) + '","sun":1,"moon":0,"ok":true}')
Add "hs_card_owed" 6 '{"owed":1}'
Add "hs_break_gift" 7 '{"hero":"Sciel","want":"Moon","sun":0,"moon":1,"ok":true}'
Add "hs_omen" 7 '{"skill":"GrimPrediction","sun_given":false,"moon_given":true}'
Add "hs_twilight" 9 '{"on":true,"bonus":0.75,"cards":3}'
Add "hs_twilight" 3 '{"on":true,"bonus":1,"cards":4}'
Add "armor_hit" 3 ('{"enemy":true,"by":"Sciel","plates":2,"broken":false,"pierced":false,"half":true,"mult":1,"times":' + $(if ($spoil) { "0.81" } else { "0.905" }) + '}')
Add "armor_hit" 3 '{"enemy":true,"by":"Lune","plates":2,"broken":false,"pierced":false,"half":false,"mult":1,"times":0.81}'
Add "bleed_hit" 3 '{"enemy":"SM_Portier","spot":0,"skill":"GrimPrediction","cards":4,"all":150,"lost":150,"new_stacks":4,"each":5,"stacks":4,"left":60}'
Add "bleed_ui" 3 '{"spot":0,"text":"BLEED 4","own_bar":true}'
Add "bleed_tick" 4 ('{"spot":0,"wanted":20,"lost":' + $(if ($spoil) { '10,"ok":false' } else { '20,"ok":true' }) + ',"stacks":4,"info":"reasons: x"}')
Add "bleed_harvest" 5 '{"stacks":4,"heal":0.2,"fallen":1,"raised":1}'
Add "bleed_heal" 5 '{"spot":0,"ok":true}'
Add "bleed_raise" 5 '{"spot":2}'
Add "hs_mayhem_raised" 6 ('{"spot":2,"ok":' + $(if ($spoil) { "false" } else { "true" }) + '}')
Add "bleed_burst" 8 '{"spot":0,"wanted":80,"lost":80,"ok":true,"stacks":4,"info":"reasons: x"}'
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
if ($sc.name -like "*host") { Set-Content (Join-Path $dir "recording.jsonl") '{"type": "TurnStart"}' }
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"battle ended"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SPOIL = $spoil; $work = Join-Path $root "work$spoil"
        & (Join-Path $PSScriptRoot "bleed-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -NoWait -Stages "first,card,host,client,play" -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 5) "five fights"
        Check ($(if ($spoil) { $said.Count -eq 5 } else { $said.Count -eq 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem $run -Recurse -Filter scenario.json) { Write-Host "SCENARIO $($s.Directory.Name) $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
    Write-Host "FAKE $(Get-Content (Join-Path $run 'host\fakeclient.json') -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)"
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
