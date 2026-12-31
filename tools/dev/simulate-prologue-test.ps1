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
$client = [bool]$sc.join
if ($sc.explore[0].do -ne "scene_pair" -or $sc.new_game -eq $client -or $sc.launch_args -notcontains $(if ($client) { "-e33join=1" } else { "-e33role=host" })) { throw "scenario" }
Set-Content (Join-Path $env:SIM_SAVES "123\EXPEDITION_0.sav") "changed by the game"
$bad = $env:SIM_BAD -eq "1"   # what the failed evening looked like: nobody waits for anybody
$l = New-Object Collections.ArrayList
function E($ts, $ev, $data) { [void]$l.Add((@{ ts = $ts; ev = $ev; data = $data } | ConvertTo-Json -Compress)) }
E 1 "coop_sequence_started" @{}
if ($sc.explore[0].until -eq "plays") {
    E 17 "coop_scene_wait" @{ scene = "MyFlowerP1"; on = $false; waited_s = $(if ($bad) { 240 } else { 15.1 }); timeout = $true }
    E 18 "tr_scene_pair" @{ what = "plays" }
} else {
    if (-not $client -and -not $bad) { E 5 "tr_scene_at" @{ part = 0; waits = $true; at = 0.1 }; E 13 "coop_scene_wait" @{ scene = "MyFlowerP1"; on = $false; waited_s = 12.2; timeout = $false } }
    E 14 "tr_scene_pair" @{ what = "plays" }
    if (-not $bad) { E 20 "coop_scene_ahead" @{ on = $true; paused = $true }; E 27 "coop_scene_ahead" @{ on = $false; waited_s = 7.1 } }
    E 31 "tr_scene_pair" @{ what = "own_pause" }
    1..12 | ForEach-Object { E (31 + $_ / 4) "tr_scene_at" @{ part = 3; paused = $true; at = 9 } }
    E 40 "tr_scene_pair" @{ what = "wants_skip" }
    E $(if ($client -ne $bad) { 41 } else { 46.3 }) "tr_scene_pair" @{ what = "skipped" }
    if (-not $client) { E 55 "coop_scene_wait" @{ scene = "PrologueTitle"; on = $false; waited_s = 8.1; timeout = $false } }
    E 66 "tr_scene_pair" @{ what = "title_over" }
    if (-not $client) { E 80 "coop_barrier_release" @{ waited_s = 5.9; timeout = $false } }
}
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
# The stand-in player: writes the last line that the real one would.
$standIn = Join-Path $root "stand-in.exe"
Add-Type -OutputType ConsoleApplication -OutputAssembly $standIn -TypeDefinition @'
using System; using System.IO;
class P { static void Main(string[] a) {
    string log = a[Array.IndexOf(a, "--log") + 1], script = a[Array.IndexOf(a, "--script") + 1];
    if (a[0] != "scenes" || !File.Exists(script)) return;
    File.WriteAllText(log, "{\"ts\":1,\"ev\":\"done\",\"data\":{\"ok\":true,\"steps\":10,\"of\":10,\"game_ahead_s\":0.4,\"game_behind_s\":1.2}}\r\n");
    System.Threading.Thread.Sleep(script.Contains("old-build") ? 0 : 60000);
} }
'@
$env:SIM_SAVES = $saves
$bad = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:bad++ } }
try {
    function Run-It { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "prologue-test.ps1") -Build $build -FakePeer $standIn -Win64 $win64 -Saves $saves -Work $work -SteamExe $fake *>&1 | Out-String }
    $out = Run-It
    Write-Host $out
    Check ($out -notmatch "BAD|WRONG|STOP") "a good run has no BAD line"
    Check ($out.TrimEnd().EndsWith("True")) "ends with True"
    Check (([regex]::Matches($out, "(?m)^\s+OK ")).Count -eq 17) "all 17 looks are there"
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
    Check ((Get-Content (Join-Path $saves "123\EXPEDITION_0.sav")) -eq "prologue") "the save is back"
    Check (@(Get-ChildItem $work -Filter "*-prologue.zip").Count -eq 1) "one zip"
    Check (-not (Get-Process "stand-in" -ErrorAction SilentlyContinue)) "no stand-in is left"
    $env:SIM_BAD = "1"
    $out = Run-It
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and ([regex]::Matches($out, "(?m)^\s+BAD ")).Count -ge 5) "a run where nobody waits ends with False"
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back again"
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $bad
