# Runs players-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would, and a small program
# takes the place of fakepeer.exe. It gets its place in the game only 2 s after its start, so that two started at once would show.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "e33coop-test"), $tools | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "x"; Set-Content (Join-Path $saves "auto.sav") "mine"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
Add-Type -OutputType ConsoleApplication -OutputAssembly (Join-Path $tools "fakepeer.exe") -TypeDefinition @'
using System; using System.IO; using System.Linq; using System.Threading;
static class P {
    static string Arg(string[] a, string k) { int i = Array.IndexOf(a, k); return i < 0 ? "" : a[i + 1]; }
    static void Main(string[] a) {
        string log = Arg(a, "--log"), dir = Path.GetDirectoryName(log);
        if (a[0] == "host") { File.WriteAllText(log, File.ReadAllText(Arg(a, "--replay")).Contains("BuildOffer") ? "bad replay" : "ok"); Thread.Sleep(60000); return; }
        int id = Directory.GetFiles(dir, "player?.jsonl").Count(f => File.ReadAllText(f).Contains("Welcome")) + 1;
        Thread.Sleep(2000);
        if (!File.ReadAllText(Arg(a, "--script")).Contains("\"defense_turns\"")) return;
        File.WriteAllText(log, "{\"ev\":\"recv\",\"data\":{\"msg\":{\"type\":\"Welcome\",\"player_id\":" + id + "}}}\n" + File.ReadAllText(Path.Combine(dir, "sim-" + id + ".txt")));
        File.WriteAllText(Arg(a, "--record"), "{\"dir\":\"h2c\",\"type\":\"BuildOffer\"}\n{\"dir\":\"h2c\",\"type\":\"TurnStart\"}\n");
        Thread.Sleep(60000);   // stopped by the script
    }
}
'@
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$isHost = $sc.launch_args -contains "-e33role=host"
$n = @($sc.party).Count
if ($sc.actions -isnot [array] -or $sc.actions[0].combo -isnot [array] -or $sc.defense_turns[0] -isnot [array] -or $sc.add_heroes -isnot [array] -or $sc.done.Frey -ne 1) { throw "scenario" }
if (-not (Select-String -Path $env:LINEUPS -SimpleMatch ('{"' + $sc.encounter + '",') -Quiet)) { throw "no such fight" }
if ($isHost -and (($sc.launch_args -contains "-e33maxplayers=4") -ne ($n -eq 4) -or $sc.wait_players -ne $n - 1)) { throw "players" }
$bad = $env:SIM_BAD -eq "host" -or ($env:SIM_BAD -eq "seat" -and -not $isHost)
# The heroes' places in a fight, and whose they are. As in the real logs of 2027-01-01.
$hero = @{ 0 = "Lune"; 1 = "Maelle"; 2 = "Noah"; 3 = "Sciel" }; $owner = @{ 2 = 0; 0 = 1; 1 = 2; 3 = 3 }
$order = @("E", 2, 0, 1, 3, "E") | Where-Object { $_ -ne 3 -or $n -eq 4 }; $order = @($order) + @($order) + @("E")
$me = $(if ($isHost) { 0 } else { $n - 1 })
$l = @('{"ev":"mod_awake","data":{}}'); $peer = @{}; foreach ($p in 1..3) { $peer[$p] = @() }
$say = { param($p, $ev, $msg) $peer[$p] += '{"ev":"' + $ev + '","data":{"msg":' + $msg + '}}' }
$owners = @($hero.Keys | Sort-Object | Where-Object { $_ -ne 3 -or $n -eq 4 } | ForEach-Object { '{"spot":' + $_ + ',"char":"BP_' + $hero[$_] + '_Battle_C","player":' + $(if ($bad -and $_ -eq 1) { 1 } else { $owner[$_] }) + '}' }) -join ","
foreach ($p in 1..3) { & $say $p "recv" ('{"type":"BattleStart","battle":1,"owners":[' + $owners + ']}') }
for ($t = 1; $t -le $order.Count; $t++) {
    $s = $order[$t - 1]; $foe = $s -is [string]
    $actor = $(if ($foe) { "SM_Portier_C" } else { "BP_$($hero[$s])_Battle_C" })
    $l += '{"ev":"tr_turn","turn":' + $t + ',"data":{"actor":"' + $actor + '"}}'
    $l += '{"ev":"coop_turn_begin","turn":' + $t + ',"data":{"actor_kind":' + [int]$foe + ',"actor_spot":' + $(if ($foe) { 0 } else { $s }) + '}}'
    foreach ($p in 1..3) { if (-not $bad -or $p -ne 2 -or $t -ne 4) { & $say $p "recv" ('{"type":"TurnStart","battle":1,"turn":' + $t + ',"actor":"' + $actor + '"}') } }
    if ($foe) {
        foreach ($h in 0, 1, 2) {
            $res = $(if ($owner[$h] -in 1, 3) { 2 } else { 1 })
            if ($owner[$h] -eq $me) { $l += '{"ev":"coop_defense_local","turn":' + $t + ',"data":{"spot":' + $h + ',"hit":1,"result":0}}' }
            else { $l += '{"ev":"coop_defense_imposed","turn":' + $t + ',"data":{"spot":' + $h + ',"owner":' + $owner[$h] + ',"received":' + $(if ($bad) { "false" } else { "true" }) + ',"result":' + $res + '}}' }
        }
    } else {
        $o = $owner[$s]
        if ($o -eq $me) { if (-not $bad) { $l += '{"ev":"tr_action","turn":' + $t + ',"data":{"actor":"' + $actor + '"}}' } } else { $l += '{"ev":"coop_remote_action","turn":' + $t + ',"data":{"spot":' + $s + '}}' }
        if ($o) { & $say $o "send" ('{"type":"ActionCommand","battle":1,"turn":' + $t + ',"spot":' + $s + '}') }
    }
}
if ($bad) { $l += '{"ev":"coop_player_unresponsive","turn":5,"data":{"player":2}}'; $l += '{"ev":"coop_resync","turn":6,"data":{"diff":{"hp":1}}}' }
foreach ($p in 1..3) { [IO.File]::WriteAllLines((Join-Path $dir "sim-$p.txt"), [string[]]$peer[$p]) }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"everything planned was played"}'
$saves = Join-Path $PSScriptRoot "saves"
Set-Content (Join-Path $saves "auto.sav") "rested"; Set-Content (Join-Path $saves "new.sav") "rested"
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "14", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$env:LINEUPS = Join-Path $PSScriptRoot "..\..\native\common\lineups.hpp"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$wrong = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
try {
    foreach ($case in "4 good", "3 good", "4 host", "4 seat") {
        $n, $spoil = $case -split " "
        $env:SIM_BAD = $spoil; $work = Join-Path $root "work-$n$spoil"
        $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "players-test.ps1") -Build $build -Tools $tools -Players $n -Win64 $win64 -Saves $saves -SteamExe $fake -SettleSec 1 -PauseSec 2 -Work $work *>&1 | Out-String
        Write-Host $out
        $bad = ([regex]::Matches($out, "(?m)^\s*BAD ")).Count
        # Spoiled host: no hero for the third player, three players' turns, one missed turn, one player's hits (the third has no hero), trouble.
        # Spoiled seat: a correction, no own turns, three players' hits, trouble.
        Check ($bad -eq @{ good = 0; host = 9; seat = 5 }[$spoil]) "$case, BAD lines: $bad"
        Check ($out.Contains("Launch 2 is left out") -eq ($spoil -eq "host")) "the second launch only after a good first one"
        Check ($out.TrimEnd().EndsWith($(if ($spoil -eq "good") { "True" } else { "False" }))) "the last word"
        Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
        Check ((Get-Content (Join-Path $saves "auto.sav")) -eq "mine" -and -not (Test-Path (Join-Path $saves "new.sav"))) "the saves are as before"
        Check (-not (Get-Process "fakepeer" -ErrorAction SilentlyContinue)) "no stand-in left running"
        $run = @(Get-ChildItem $work -Directory)[0].FullName
        if ($spoil -ne "host") { Check ((Get-Content (Join-Path $run "last-seat\stand-in.jsonl")) -eq "ok") "the recording was replayed without the builds" }
        $z = [IO.Compression.ZipFile]::OpenRead("$run.zip"); $sav = @($z.Entries | Where-Object { $_.Name -like "*.sav" }).Count; $z.Dispose()
        Check ($sav -eq 0) "no saves in the zip"
    }
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $wrong
