# Runs data-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
# Checks: every launch gets a valid scenario, wrong enemy levels stop it before the fights, -Resume plays only what is missing, the installed build comes back.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test"), (Join-Path $win64 "ue4ss") | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"
Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root "steam.exe")
Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root "SandFall-Win64-Shipping.exe")
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$hp = $(if ($env:SAME_LEVEL) { 696 } else { 100 * (1 + [int]$sc.enemy_level) })
if ($sc.encounter) {
    $line = '{"ts":1.5,"inst":"solo","ev":"fight_summary","turn":9,"data":{"encounter":"x","result":0,"turns":9,"rounds":3.5,"hero_best_turn":{"damage":5,"pct":12.5,"by":"","on":"a","turn":2},"enemy_best_turn":{"damage":5,"pct":40,"by":"a","on":"Frey","turn":2},"heroes":[{"name":"Frey","fell":true,"stats":{"1":5}}],"enemies":[{"name":"a","max_hp":' + $hp + ',"stats":{"1":5}}]}}'
    Set-Content (Join-Path $dir "e33coop-solo.jsonl") $line
}
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"battle ended"}'
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$common = @{ Build = $build; Win64 = $win64; Saves = $saves; SteamExe = $fake; SettleSec = 1 }
$test = Join-Path $PSScriptRoot "data-test.ps1"
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'BAD' }) $text"; if (-not $ok) { $script:bad++ } }
function Count($work) { @(Get-ChildItem $work -Recurse -Filter result.json).Count }
$installed = { (Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed" }
try {
    $work = Join-Path $root "same"; $env:SAME_LEVEL = "1"
    & $test @common -Work $work -Only "curve,skills1,goblu-weak"
    Check ((Count $work) -eq 2) "same health at every level: stopped before the fight"
    Check (& $installed) "installed build back"
    $env:SAME_LEVEL = ""
    $work = Join-Path $root "full"
    & $test @common -Work $work
    Check ((Count $work) -eq 28) "all launches played: $(Count $work) of 28"
    Check (& $installed) "installed build back"
    $run = @(Get-ChildItem $work -Directory)[0].FullName
    foreach ($s in Get-ChildItem $run -Recurse -Filter scenario.json) { Write-Host "SCENARIO $($s.Directory.Name) $(Get-Content $s.FullName -Raw | ConvertFrom-Json | ConvertTo-Json -Depth 12 -Compress)" }
    Remove-Item (Join-Path $run "lampmaster-strong\result.json")
    $old = (Get-Item (Join-Path $run "goblu-weak\result.json")).LastWriteTime
    & $test @common -Work $work -Resume $run
    Check ((Count $work) -eq 28 -and (Get-Item (Join-Path $run "goblu-weak\result.json")).LastWriteTime -eq $old) "resume played only the missing one"
    Check (Test-Path "$run.zip") "zip written"
} finally { Stop-Process -Id $steam.Id -Force }
if ($bad) { exit 1 }
