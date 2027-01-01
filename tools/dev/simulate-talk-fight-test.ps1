# Runs talk-fight-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes the files that the game would.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "sim"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $work = Join-Path $root "work"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"; $kept = Join-Path $win64 "ue4ss\Mods\E33Coop\logs\20261231-155939"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "123"), $work, $tools, $kept | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "123\EXPEDITION_0.sav") "prologue"; Set-Content (Join-Path $kept "snapshot.sav") "GVAS"
New-Item -ItemType Directory -Force (Join-Path $saves "e33coop-test") | Out-Null; Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "meadow"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $root $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$stage = $sc.name -replace "talkfight_", ""
if ($stage -in "chain", "film", "lost", "whole") {
    $paths = @($sc.explore | Where-Object { $_.do -eq "game_action" }); $plays = @($sc.explore | Where-Object { $_.do -eq "scenes" })
    if ($paths.Count -ne $(switch ($stage) { "lost" { 0 } "film" { 3 } default { 3 } }) -or $plays.Count -lt 1 -or [bool]$plays[0].skip_s -eq ($stage -eq "whole") -or ($sc.explore | ForEach-Object { $_.do })[-1] -ne "end") { throw "scenario $stage" }
    $l = New-Object Collections.ArrayList
    function S($ts, $ev, $data) { [void]$l.Add((@{ ts = $ts; ev = $ev; turn = -1; data = $data } | ConvertTo-Json -Compress -Depth 5)) }
    S 1 "tr_step" @{ do = "wait_join" }
    $list = "MCS_MyFlower_P2", "MCS_TheGommage_P1", "MCS_TheGommageP2_PreRender", "MCS_TheExpeditionFestival", "MCS_TheDeparture_V2_Prerender", "MCS_TheEndOfExpedition33"
    $folder = @{ MCS_TheGommage_P1 = "Lumiere/Act01/TheGommage"; MCS_TheGommageP2_PreRender = "Lumiere/Act01/TheGommage"; MCS_TheExpeditionFestival = "Lumiere/Act01/ExpeditionFestival"; MCS_TheDeparture_V2_Prerender = "Lumiere/Act01/TheDeparture" }
    if ($stage -eq "lost") { $list = $list[1..3]; S 9 "coop_scene_action" @{ how = "ran" } }
    if ($stage -eq "film") { $list = @($list[4]) * 3 + $list[5]; foreach ($i in 1..3) { S ($i * 10 + 9) "coop_scene_film" @{ on = $false; why = "scene_ahead"; over = $true; moved_s = 0; held_s = 4 }; S ($i * 10 + 9) "coop_map_load_end" @{ level = "Level_SpringMeadows_Main_V2" } }; S 60 "game_message_box" @{} }
    $t = 10
    foreach ($n in $list) {
        if ($env:SIM_BAD -eq "1" -and $n -eq "MCS_TheGommageP2_PreRender") { 1..280 | ForEach-Object { S ($t + $_) "tr_scenes" @{ stands_still = $true; on = $false } }; S ($t + 281) "coop_barrier_release" @{ waited_s = 280 }; break }   # that evening
        S $t "coop_scene_here" @{ scene = "/Game/Cinematics/$($folder[$n])/$n.$n" }; S ($t + 1) "coop_scene_wait" @{ on = $false; waited_s = 0.5; timeout = $false }; S ($t + 1) "coop_scene_film" @{ on = $false; moved_s = 0.1 }; S ($t + 1) "coop_scene_place" @{ known = $true; scene = "$n.$n" }; S ($t + 1) "tr_scenes" @{ stands_still = $false; on = $true }; if ($stage -ne "whole") { S ($t + 8) "tr_scene_skip" @{} }; S ($t + 9) "coop_sequence_finished" @{}; $t += 10 }
    if ($stage -eq "lost") { S 90 "tr_stays_free" @{ s = 45; stood_still_s = 0 } }
    [IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
    Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"explore end"}'
    Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "8", "127.0.0.1" -WindowStyle Hidden
    exit
}
if ($stage -eq "body") {
    $do = @($sc.explore | ForEach-Object { $_.do })
    if (@($do | Where-Object { $_ -eq "lose_body" }).Count -ne 4 -or $do[-1] -ne "end" -or $sc.launch_args -notcontains "-e33owners=Lune:1" -or (Get-Content (Join-Path $env:SIM_SAVES "$($sc.save).sav")) -ne "meadow") { throw "scenario $stage" }
    $l = New-Object Collections.ArrayList
    function B($ts, $ev, $data) { [void]$l.Add((@{ ts = $ts; ev = $ev; turn = -1; data = $data } | ConvertTo-Json -Compress -Depth 5)) }
    B 1 "tr_step" @{ do = "wait_join" }
    $bad = $env:SIM_BAD -eq "1"   # that evening: the old body is kept, and the new one hidden
    foreach ($t in 10, 30, 50) { B $t "tr_lose_body" @{ bodies = 1 }; if (-not $bad) { B ($t + 0.1) "own_dropped" @{ why = "destroyed by the game" } }; B ($t + 2) "tr_body_gone" @{ bodies = 1; called = 0 }; B ($t + 12) "tr_bodies" @{ bodies = 1; hidden = [int]$bad } }
    B 70 "coop_scene_here" @{ scene = "/Game/Cinematics/SpringMeadow/LuminizerIntro/MCS_LuminizerIntro.MCS_LuminizerIntro" }; B 90 "tr_bodies" @{ bodies = 1; hidden = 0 }
    [IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
    Set-Content (Join-Path $dir "result.json") '{"status":"pass","reason":"explore end"}'
    Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "8", "127.0.0.1" -WindowStyle Hidden
    exit
}
$client = $stage -eq "join"; $watches = $client -or $stage -in "watch", "duel", "victory"
$do = @($sc.explore | ForEach-Object { $_.do })
if ($client -and -not (Test-Path (Join-Path $env:SIM_SAVES "..\closed-once"))) {   # as in the test of build 183: a launch that closes itself before the mod is loaded
    Set-Content (Join-Path $env:SIM_SAVES "..\closed-once") "x"
    New-Item -ItemType Directory -Force (Join-Path $env:SIM_SAVES "..\Crashes\UECC-1") | Out-Null
    Set-Content (Join-Path $env:SIM_SAVES "..\Crashes\UECC-1\CrashContext.runtime-xml") "x"
    Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "4", "127.0.0.1" -WindowStyle Hidden
    exit
}
if ([bool]$sc.join -ne $client -or ($sc.cards -eq "mod") -ne $watches -or $do[-1] -ne "end" -or ($do -notcontains "battle" -and $stage -ne "duel") -or (-not $watches -and $do -notcontains "interact") -or
    ($stage -in "watch", "duel", "victory") -ne ($do -contains "reassign") -or [bool]$sc.stay_on_victory -ne ($stage -eq "victory") -or $sc.defense_turns.Count -ne 2 -or $sc.defense_turns[0][0] -ne "dodge" -or $sc.trace.Count -ne 7 -or
    ($sc.explore | Where-Object { $_.do -eq "teleport" -and $_.pos.Count -ne 3 }) -or (-not $client -and -not (Test-Path (Join-Path $env:SIM_SAVES "$($sc.save).sav")))) { throw "scenario $stage" }
Set-Content (Join-Path $env:SIM_SAVES "123\EXPEDITION_0.sav") "changed by the game"
$bad = $env:SIM_BAD -eq "1" -and $watches   # what happened that evening: a card never lets the game go on
$l = New-Object Collections.ArrayList
function E($ts, $ev, $data, $turn = -1) { [void]$l.Add((@{ ts = $ts; ev = $ev; turn = $turn; data = $data } | ConvertTo-Json -Compress -Depth 5)) }
E 1 "tr_step" @{ do = "wait_join" }
if ($stage -eq "play" -or $client) { 1..3 | ForEach-Object { E (1 + $_) "coop_line" @{ n = $_ } }; if (-not $client) { E 5 "tr_talk_state" @{ when = "space" }; E 9 "coop_line" @{ n = 4 }} else { E 9 "coop_line" @{ n = 4 } } }
if ($stage -ne "duel") { 1..14 | ForEach-Object { E (100 + $_) "coop_line" @{ n = $_ }; if ($watches -and $_ -gt 1) { E (99.5 + $_) "coop_line_next" @{ try = 1 } } } }
E 116 "coop_choice_asked" @{}; E 118 "coop_line" @{ n = 15 }
if ($stage -eq "play") { E 116 "coop_question_wait" @{ on = $true } }
if ($bad) { E 116 "coop_line_stuck" @{ here = 3 } }
foreach ($t in 1..$(if ($bad) { 1 } else { 5 })) { E (120 + 10 * $t) "coop_turn_begin" @{ actor_kind = 1 - $t % 2 } $t }
foreach ($c in 1..3) { E (130 + $c) "coop_tutorial" @{ open = $true }; if ($watches) { E (130.5 + $c) "coop_tutorial_watcher" @{ try = 1; key = "SpaceBar" } }; E (130.8 + $c) "coop_tutorial" @{ open = $false; read_s = 0.8; game_paused = ($bad -and $c -eq 3) } }
if (-not $bad) { E 180 "tr_battle_end" @{ result = 1 } 5 } else { E 150 "coop_force_end" @{ step = 1 } }
if ($stage -eq "victory") { E 190 "coop_victory_needed" @{ why = "talk"; shown_s = 12.1 }; E 192 "coop_victory_close" @{ try = 1 }; E 192.2 "tr_victory_left" @{ ok = $true }; E 192.3 "coop_line" @{ n = 16 } }
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $dir "result.json") $(if ($bad) { '{"status":"fail","reason":"talk stuck at line 7, game paused"}' } else { '{"status":"pass","reason":"explore end"}' })
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "8", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
# The stand-in player: writes the files of the real one.
Add-Type -OutputType ConsoleApplication -OutputAssembly (Join-Path $tools "fakepeer.exe") -TypeDefinition @'
using System; using System.IO;
class P {
    static string Arg(string[] a, string k) { int i = Array.IndexOf(a, k); return i < 0 ? null : a[i + 1]; }
    static void Main(string[] a) {
        string log = Arg(a, "--log"), script = Arg(a, "--script"), replay = Arg(a, "--replay");
        if (a[0] == "client") {
            string s = File.ReadAllText(script);
            File.WriteAllText(Arg(a, "--record"), "{\"type\": \"TurnStart\"}\n{\"type\": \"BuildOffer\"}\n{\"type\": \"Tu");
            File.WriteAllText(Arg(a, "--save-out"), "GVAS");
            string o = "";
            if (s.Contains("scene_along")) { if (!s.Contains("MCS_LuminizerIntro") && !s.Contains("MCS_TheExpeditionFestival") && !s.Contains("MCS_TheDeparture")) return; File.WriteAllText(log, s.Contains("\"quit\"") ? "{\"ts\":35,\"ev\":\"along_quit\",\"data\":{}}\n" : ""); System.Threading.Thread.Sleep(60000); return; }
            if (s.Contains("\"steps\"")) {
                int lines = s.Split(new string[] { "\"line\"" }, StringSplitOptions.None).Length - 1;
                if (lines < 13) return;   // 14 pages as in the first launch (10 without it), and three times "no more lines"
                for (int n = 1; n <= 14; n++) { o += "{\"ts\":" + n + ",\"ev\":\"step\",\"data\":{\"do\":\"line\"}}\n{\"ts\":" + n + ".6,\"ev\":\"talk_seen\",\"data\":{\"what\":\"line\",\"n\":" + n + "}}\n"; }
            }
            File.WriteAllText(log, o);
        } else if (File.ReadAllLines(replay).Length != 1 || !File.Exists(Arg(a, "--snapshot"))) return;
        else File.WriteAllText(log, "");
        System.Threading.Thread.Sleep(60000);
    }
}
'@
$env:SIM_SAVES = $saves
$wrong = 0
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
function Run-It($stages = "watch,play,join,play2") { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "talk-fight-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -Work $work -SteamExe $fake -Stages $stages *>&1 | Out-String }
try {
    $out = Run-It
    Write-Host $out
    Check ($out -notmatch "BAD|STOP") "a good run has no BAD line"
    Check ($out.TrimEnd().EndsWith("True")) "ends with True"
    Check (([regex]::Matches($out, "(?m)^\s+OK ")).Count -eq 37) "all 37 looks are there: $(([regex]::Matches($out, '(?m)^\s+OK ')).Count)"
    Check ($out -match "closed itself after \d+ s" -and $out -match "crash reports copied: 1") "a launch that closes itself is done again"
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
    Check ((Get-Content (Join-Path $saves "123\EXPEDITION_0.sav")) -eq "prologue" -and -not (Test-Path (Join-Path $saves "e33coop-test\talkfight.sav"))) "the saves are back, without the test's own"
    Check (@(Get-ChildItem $work -Filter "*-talkfight.zip").Count -eq 1) "one zip"
    Check (-not (Get-Process "fakepeer" -ErrorAction SilentlyContinue)) "no stand-in is left"
    $out = Run-It "watch"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -match "starts 1 time" -and ([regex]::Matches($out, "(?m)^\s+OK ")).Count -eq 11) "the launch that matters first, alone"
    $out = Run-It "victory"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -notmatch "BAD" -and ([regex]::Matches($out, "(?m)^\s+OK ")).Count -eq 13) "the victory screen alone"
    $out = Run-It "join,play2"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -notmatch "BAD" -and $out -match "with the recording of \d+" -and $out -match "the same turns as the leader") "the last two alone, with the recording of the run before"
    $out = Run-It "chain,film,lost,whole"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -notmatch "BAD" -and $out -match "about 41 minutes" -and ([regex]::Matches($out, "(?m)^\s+OK ")).Count -eq 57) "the cutscenes: $(([regex]::Matches($out, '(?m)^\s+OK ')).Count) looks"
    $out = Run-It "film,body"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -notmatch "BAD" -and $out -match "about 8 minutes" -and $out -match "OK  the call that crashed the game was refused") "both crashes of 2026-12-31 in one run"
    $env:SIM_BAD = "1"
    $out = Run-It "body"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and $out -match "BAD the mod let go of it" -and $out -match "BAD Lune is never there but invisible") "the body that was kept ends with False"
    $out = Run-It "chain"
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and $out -match "BAD the wait after a scene" -and $out -match "BAD the game stood still") "the black picture of 2026-12-31 ends with False"
    $out = Run-It
    Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and ([regex]::Matches($out, "(?m)^\s+BAD ")).Count -ge 10 -and $out -match "straight into the duel") "the evening that broke ends with False"
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back again"
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue }
exit $wrong
