# Runs rest-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test"), $tools | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"; Set-Content (Join-Path $saves "auto.sav") "mine"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe", "tools\fakepeer.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
if ($sc.explore.Count -ne 11 -or $sc.explore[2].do -ne "world_battle" -or $sc.explore[8].until -ne "rests_applied") { throw "scenario" }
$who = Get-Content (Join-Path $dir "stand-in.json") -Raw | ConvertFrom-Json
if ($who.steps.Count -ne 2 -or $who.steps[0].n -ne 2 -or $who.defense_turns[0][0] -ne "parry") { throw "stand-in" }
$bad = $env:SIM_BAD -eq "1"
$l = @('{"ev":"tr_explore_resume","data":{}}', '{"ev":"coop_rest_team","data":{"ok":true,"waited_s":30,"health_before":"Frey 160","health":"Frey 160","items":""}}')
$l += '{"ev":"coop_rest_area","data":{"ok":true,"waited_s":30,"beaten_before":1,"beaten":' + $(if ($bad) { 1 } else { 0 }) + '}}'
$l += '{"ev":"tr_tired","data":{"took":"PartyHealConsumable,Consumable_Health_Level0","health":"Frey 80","beaten":0}}'
if (-not $bad) { $l += '{"ev":"coop_rest_team","data":{"ok":true,"waited_s":0,"health_before":"Frey 80","health":"Frey 160","items":"item:Consumable_Health_Level0=1,item:PartyHealConsumable=1"}}' }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
if (-not $bad) { Set-Content (Join-Path $dir "stand-in.jsonl") '{"ev":"rest_received","data":{"from":0}}' }
Set-Content (Join-Path $dir "result.json") '{"status":"ok","reason":"explore end"}'
$saves = Join-Path $PSScriptRoot "saves"
Set-Content (Join-Path $saves "auto.sav") "rested"; Set-Content (Join-Path $saves "new.sav") "rested"
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "6", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$wrong = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
try {
    foreach ($spoil in "", "1") {
        $env:SIM_BAD = $spoil; $work = Join-Path $root "work$spoil"
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "rest-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -Work $work *>&1 | Out-String
        Write-Host $out
        $n = ([regex]::Matches($out, "(?m)^\s+BAD ")).Count
        Check ($(if ($spoil) { $n -eq 4 } else { $n -eq 0 })) "BAD lines: $n"
        Check ($out.TrimEnd().EndsWith($(if ($spoil) { "False" } else { "True" }))) "the last word"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
        Check ((Get-Content (Join-Path $saves "auto.sav")) -eq "mine" -and -not (Test-Path (Join-Path $saves "new.sav"))) "the saves are as before"
        $zip = @(Get-ChildItem $work -Filter "*-rest.zip"); Check ($zip.Count -eq 1) "one zip"
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $z = [IO.Compression.ZipFile]::OpenRead($zip[0].FullName); $sav = @($z.Entries | Where-Object { $_.Name -like "*.sav" }).Count; $z.Dispose()
        Check ($sav -eq 0) "no saves in the zip"
    }
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $wrong
