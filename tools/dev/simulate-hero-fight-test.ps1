# Runs hero-fight-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test"), $tools | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe", "tools\fakepeer.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$stage = $sc.name -replace "herofight_", ""
if ($sc.party.Count -ne $(if ($stage -eq "late") { 2 } else { 1 }) -or ($stage -eq "late") -ne [bool]$sc.late_hero -or $sc.learn.Count -ne 1 -or $sc.defense_turns.Count -ne 3 -or ($stage -eq "host" -and $sc.gives.Count -ne 4)) { throw "scenario" }
$bad = $env:SIM_BAD -eq "1"
$l = @('{"ev":"tr_party","data":{"party":"Frey"}}')
if ($stage -eq "host") { foreach ($k in "open+ right+ ", "open+ ", "open+ down+ right+ ", "open+ ") { $l += '{"ev":"tr_give","turn":4,"data":{"keys":"' + $(if ($bad) { "open- " } else { $k }) + '"}}' } }
if ($stage -eq "late") {
    $l += '{"ev":"tr_give","turn":0,"data":{"keys":"open+ right+ "}}', '{"ev":"tr_give","turn":0,"data":{"keys":"open+ "}}'
    if (-not $bad) { $l += '{"ev":"coop_hero_shared","turn":0,"data":{"hero":"Lune","spot":0,"from":1,"player":0}}' }
    foreach ($t in 1..6) { $l += '{"ev":"coop_turn_begin","turn":' + $t + ',"data":{"owners":"' + $(if ($bad) { "0=1,2=1" } else { "0=0,2=1" }) + '","actor_kind":0,"actor_spot":0}}' }
} elseif ($stage -ne "client") { $l += '{"ev":"coop_hero_joined_fight","turn":0,"data":{"hero":"Lune","spot":1,"player":' + $(if ($bad) { 0 } else { 1 }) + '}}' }
if ($stage -ne "late") { foreach ($t in 1..$(if ($bad) { 5 } else { 15 })) {
    $o = $(if ($t -lt 5) { "0=0,1=1" } elseif ($t -lt 9 -or $bad) { "0=1,1=1" } else { "0=1,1=0" })
    if ($bad -and $stage -eq "client" -and $t -eq 5) { $o = "0=0,1=1" }
    $l += '{"ev":"coop_turn_begin","turn":' + $t + ',"data":{"owners":"' + $o + '","actor_kind":0,"actor_spot":' + ($t % 2) + '}}'
} }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
if ($stage -eq "host") { Set-Content (Join-Path $dir "recording.jsonl") '{"type": "TurnStart"}' }
Set-Content (Join-Path $dir "result.json") '{"status":"fail","reason":"max_turns exceeded"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "6", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$wrong = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SIM_BAD = $spoil; $work = Join-Path $root "work$spoil"
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "hero-fight-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work *>&1 | Out-String
        Write-Host $out
        $n = ([regex]::Matches($out, "(?m)^\s+BAD ")).Count
        Check ($(if ($spoil) { $n -eq 7 } else { $n -eq 0 })) "BAD lines: $n"
        Check ($out.TrimEnd().EndsWith($(if ($spoil) { "False" } else { "True" }))) "the last word"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
        Check (@(Get-ChildItem $work -Filter "*-herofight.zip").Count -eq 1) "one zip"
        Check (@(Get-ChildItem $work -Recurse -Filter fakeclient.json).Count -eq 2) "two scripts for the stand-in player"
        $work = Join-Path $root "late$spoil"   # the short one
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "hero-fight-test.ps1") -Build $build -Tools $tools -Stages late -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work *>&1 | Out-String
        Write-Host $out
        $n = ([regex]::Matches($out, "(?m)^\s+BAD ")).Count
        Check ($(if ($spoil) { $n -eq 2 } else { $n -eq 0 })) "late, BAD lines: $n"
        Check ($out.TrimEnd().EndsWith($(if ($spoil) { "False" } else { "True" }))) "late, the last word"
    }
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $wrong
