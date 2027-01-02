# Runs frost-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: four launches with valid scenarios, a good run has no BAD line, five planted faults on the joining side are reported, the installed build comes back.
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
Add "balance_rules" 0 '{"rules":"boss 25 15 15;frost on;frost 5 1 3 40;freeze 50 1 75 50;after_freeze 3 25 25;thaw any on;extra x y","unreadable":""}'
Add "frozen_look" 1 '{"who":"SM_Portier","on":true,"frozen":true,"meshes":2,"still":true}'; Add "frozen_look" 1 '{"who":"Gustave","on":true,"frozen":true,"meshes":5,"still":true}'
Add "frozen_look" 1 '{"who":"SM_Portier","on":true,"frozen":false,"meshes":2,"still":false}'; Add "frozen_look" 9 '{"who":"SM_Portier","on":false}'; Add "frozen_dress" 1 '{"who":"SM_Portier","bad":""}'
Add "frozen_still" 1 '{"who":"SM_Portier","still":true}'; Add "frost_portrait" 1 '{"spot":2,"text":"FROZEN"}'
if ($sc.name -eq "frost_look") {   # the list of looks must be there, where the launch options say, with full names
    $at = "$($sc.launch_args | Where-Object { $_ -like '-e33icelooks=*' })" -replace "^-e33icelooks=", ""
    $n = @(Get-Content $at | Where-Object { $_ -match '^\+?(skin|surface|effect|piece)\|/Game/[^|;]+/(\w+)\.\2([;|]|$)|^own\|\|' }).Count
    if ($n -lt 20 -or $n -ne @(Get-Content $at).Count) { exit 1 }
}
$l += '{"ts":1798765522.5,"ev":"look_show","turn":1,"data":{"number":1,"of":2,"over":false,"words":"Stalact","kind":"skin","name":"x","bodies":4,"bad":""}}'
$l += '{"ts":1798765526.5,"ev":"look_show","turn":1,"data":{"number":3,"of":2,"over":true,"words":"","kind":"","name":"","bodies":0,"bad":""}}'
Add "frost_unit" 1 '{"who":"SM_Portier","spot":0,"enemy":true,"base":177,"now":177,"level":4,"step":11.5,"needs":8}'
foreach ($t in 1..9) { Add "tr_turn" $t '{"actor":"A"}' }
$u = '"who":"SM_Portier","spot":0,"enemy":true,"frost":3,"frozen":0,"after":0,"game":133'
Add "frost_ui" 2 "{`"spot`":0,`"text`":`"FROST 3/9`",`"icon`":true,`"own_bar`":true}"
foreach ($t in 2, 4) { Add "frost_gain" $t ("{$u,`"speed`":" + $(if ($spoil) { 133 } else { 98 }) + ',"got":3,"lost":60,"max_hp":696}') }
foreach ($t in 4, 6) { Add "frost_frozen" $t "{$u,`"speed`":87}" }
if ($sc.name -ne "frost_ice") { Add "frost_test" 6 "{$u,`"speed`":87}" }
foreach ($a in "true", "false") { Add "frost_skip" 4 ('{"spot":0,"add":' + $a + ',"before":0,"now":1,"ok":' + $(if ($spoil) { "false" } else { "true" }) + '}') }
Add "frost_turn" 5 ("{$u}" -replace '"frozen":0', '"frozen":1')
if ($spoil) { Add "frost_acted" 6 '{}' }
foreach ($h in "1 0.25", "2 1.5", "1 1.25", "5 1.25") { Add "frost_hit" 7 ('{"on":"SM_Portier","element":' + $h.Split(" ")[0] + ',"times":' + $h.Split(" ")[1] + ',"lost":50,"landed":true}') }
foreach ($e in "thawed_by_hit", "thawed_by_ally", "out", "over", "immune") { if (-not ($spoil -and $e -eq "out")) { Add "frost_$e" 7 "{$u,`"speed`":100}" } }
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
        & (Join-Path $PSScriptRoot "frost-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -Stages "first,host,client,look,ice,play" -SettleSec 1 -NoWait -Work $work
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        $said = @(Get-Content (Join-Path $run "output.txt") | Where-Object { $_ -match "^\s*BAD" })
        Check (@(Get-ChildItem $run -Recurse -Filter result.json).Count -eq 6) "six fights"
        Check ($(if ($spoil) { $said.Count -eq 5 } else { $said.Count -eq 0 })) "BAD lines: $($said.Count)"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "installed build back"
        Check (-not (Test-Path (Join-Path $win64 "ue4ss\Mods\E33Coop\plates"))) "pictures taken out again"
        Check (Test-Path "$run.zip") "zip written"
    }
    foreach ($s in Get-ChildItem $run -Recurse -Filter scenario.json) { Write-Host "SCENARIO $($s.Directory.Name) $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
    Write-Host "FAKE $(Get-Content (Join-Path $run 'host\fakeclient.json') -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)"
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
