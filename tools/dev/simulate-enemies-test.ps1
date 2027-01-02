# Runs enemies-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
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
$game = Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe"
$tries = Join-Path $PSScriptRoot "tries.txt"; Add-Content $tries "x"
if ([int]$env:SIM_CRASHES -ge @(Get-Content $tries).Count) {   # crashes in its own startup code: the mod has only said that it is there
    [IO.File]::WriteAllText((Join-Path $dir "e33coop-x.jsonl"), '{"ev":"mod_init","data":{}}' + "`n")
    Start-Process $game -ArgumentList "-n", "3", "127.0.0.1" -WindowStyle Hidden; return
}
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$join = [bool]$sc.join
if ($sc.name -eq "shots_shared") {
    if ($sc.explore.Count -ne 4 -or $sc.explore[2].do -ne "shot_target" -or $sc.explore[3].do -ne "end") { throw "scenario" }
    $who = Get-Content (Join-Path $dir "stand-in.json") -Raw | ConvertFrom-Json
    if ($who.shoot_back -ne 3 -or $who.enemy_walk) { throw "stand-in" }
    $l = @('{"ev":"coop_shot_targets","data":{"kinds":0,"classes":4000,"ms":6.1}}'); $peer = @('{"ev":"done","data":{}}')
    if ($env:SIM_BAD -ne "1") {
        $l += '{"ev":"tr_shot_kind","data":{"kinds":5,"after_s":10.2}}'
        $l += '{"ev":"coop_shot_targets","data":{"kinds":2,"classes":4000,"ms":7.4}}', '{"ev":"coop_freeaim_world_hit","data":{"actor":"X"}}', '{"ev":"coop_freeaim_world_replayed","data":{"actor":"X","ok":true}}'
        $peer += '{"ev":"shot_heard","data":{"actor":"freeaim:X"}}'
    }
    [IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
    Set-Content (Join-Path $dir "stand-in.jsonl") $peer
    Set-Content (Join-Path $dir "result.json") '{"status":"ok","reason":"explore end"}'
    $saves = Join-Path $PSScriptRoot "saves"
    Set-Content (Join-Path $saves "auto.sav") "rested"; Set-Content (Join-Path $saves "new.sav") "rested"
    Start-Process $game -ArgumentList "-n", "6", "127.0.0.1" -WindowStyle Hidden; return
}
if ($join) { if ($sc.explore.Count -ne 4 -or -not $sc.explore[2].catches -or $sc.launch_args -notcontains "-e33freefights=1") { throw "scenario" } }
elseif ($sc.explore.Count -ne 6 -or $sc.explore[2].op -ne "enemy") { throw "scenario" }
$who = Get-Content (Join-Path $dir "stand-in.json") -Raw | ConvertFrom-Json
if ($who.enemy_walk.s -ne $(if ($join) { 12.6 } else { 14 })) { throw "stand-in" }
$bad = $env:SIM_BAD -eq "1"
$l = @(); $n = if ($bad) { 0 } else { 56 }
for ($i = 0; $i -lt $n; $i++) { $a = $i * 0.25; $l += '{"ev":"fl_enemy","data":{"is":{"enemy":"X","x":' + [int](250 * [Math]::Cos($a)) + ',"y":' + [int](250 * [Math]::Sin($a)) + ',"speed":250,"off":2}}}' }
if ($join -and -not $bad) { $l += '{"ev":"fl_enemy_caught","data":{"s":5.5,"noticed":true}}'; $l += '{"ev":"coop_battle_request","data":{"enemy":"X"}}' }
elseif (-not $bad) { $l += '{"ev":"enemy_astray","data":{"enemy":"X","player":1,"x":0,"y":0,"z":0}}'; $l += '{"ev":"fl_enemy_back","data":{"t":20}}'; $l += '{"ev":"fl_enemy_fought","data":{"s":6}}' }
$l += '{"ev":"enemy_state","data":{"mine":5,"theirs":0}}'
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
$peer = @(if ($bad) { '{"ev":"enemy_walk_taken","data":{"n":3}}' } else { '{"ev":"enemy_walk","data":{"id":1}}' })
if ($join -and -not $bad) { $peer += '{"ev":"enemy_walk_noticed","data":{"s":3.2,"n":5,"after_them":true}}', '{"ev":"fight_requested_again","data":{"enemy":"X"}}' }
Set-Content (Join-Path $dir "stand-in.jsonl") $peer
Set-Content (Join-Path $dir "result.json") '{"status":"ok","reason":"explore end"}'
$saves = Join-Path $PSScriptRoot "saves"
Set-Content (Join-Path $saves "auto.sav") "rested"; Set-Content (Join-Path $saves "new.sav") "rested"
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "6", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$wrong = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
try {
    foreach ($case in "good", "bad", "crash-once", "crash-always", "join-good", "join-bad", "shots-good", "shots-bad") {
        $join = [int]($case -like "join-*"); $shots = [int]($case -like "shots-*")
        $spoil = if ($case -like "*bad") { "1" } else { "" }
        $env:SIM_CRASHES = @{ "crash-once" = "1"; "crash-always" = "9" }[$case]
        Remove-Item (Join-Path $root "tries.txt") -ErrorAction SilentlyContinue
        $env:SIM_BAD = $spoil; $work = Join-Path $root "work-$case"
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "enemies-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -SteamExe $fake -Joining $join -Shots $shots -SettleSec 1 -PauseSec 2 -Work $work *>&1 | Out-String
        Write-Host $out
        $n = ([regex]::Matches($out, "(?m)^\s+BAD ")).Count
        $want = @{ good = 0; bad = 9; "crash-once" = 0; "crash-always" = 0; "join-good" = 0; "join-bad" = 8; "shots-good" = 0; "shots-bad" = 5 }[$case]
        Check ($n -eq $want) "$case, BAD lines: $n"
        $crashes = ([regex]::Matches($out, "before the main menu")).Count
        Check ($crashes -eq [int]@{ "crash-once" = 1; "crash-always" = 3 }[$case]) "startup crashes noticed: $crashes"
        if ($case -eq "crash-always") { Check ($out.Contains("the game did not come up")) "says that the game never came up" }
        Check ($out.TrimEnd().EndsWith($(if ($case -in "bad", "crash-always", "join-bad", "shots-bad") { "False" } else { "True" }))) "the last word"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
        Check ((Get-Content (Join-Path $saves "auto.sav")) -eq "mine" -and -not (Test-Path (Join-Path $saves "new.sav"))) "the saves are as before"
        $zip = @(Get-ChildItem $work -Filter $(if ($shots) { "*-shots.zip" } elseif ($join) { "*-enemies-join.zip" } else { "*-enemies.zip" })); Check ($zip.Count -eq 1) "one zip"
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $z = [IO.Compression.ZipFile]::OpenRead($zip[0].FullName); $sav = @($z.Entries | Where-Object { $_.Name -like "*.sav" }).Count; $z.Dispose()
        Check ($sav -eq 0) "no saves in the zip"
    }
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $wrong
