# Runs prologue-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $work = Join-Path $root "work"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "123"), $work | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "123\EXPEDITION_0.sav") "prologue"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
if (-not $sc.new_game -or $sc.explore[0].do -ne "scene_check" -or $sc.launch_args -notcontains "-e33role=host") { throw "scenario" }
Set-Content (Join-Path $env:SIM_SAVES "123\EXPEDITION_0.sav") "changed by the game"
$l = @('{"ev":"coop_sequence_started","data":{}}', '{"ev":"coop_sequence_finished","data":{}}')
foreach ($w in @("running", 4, "true"), @("game_paused", 0, "true"), @("running_again", 3.9, "true"), @("skip_menu", 0, "true"), @("skip_refused", 0, "true"), @("skip_allowed", 0, "true")) {   # true: the next scene is on by then (the run of 2026-12-31)
    $l += '{"ev":"tr_scene_check","data":{"what":"' + $w[0] + '","moved_s":' + $w[1].ToString([Globalization.CultureInfo]::InvariantCulture) + ',"playing":' + $w[2] + '}}' }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:SIM_SAVES = $saves
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "prologue-test.ps1") -Build $build -Win64 $win64 -Saves $saves -Work $work -SteamExe $fake *>&1 | Out-String
    Write-Host $out
    Check ($out -notmatch "BAD|WRONG|STOP") "a good run has no BAD line"
    Check ($out.TrimEnd().EndsWith("True")) "ends with True"
    Check ($out -match "6 of 6 looks") "all looks are read"
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
    Check ((Get-Content (Join-Path $saves "123\EXPEDITION_0.sav")) -eq "prologue") "the save is back"
    Check (@(Get-ChildItem $work -Filter "*-prologue.zip").Count -eq 1) "one zip"
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $bad
