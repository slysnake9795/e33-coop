# Runs every-scene-test.ps1 from start to end without the game, in GitHub Actions: a stand-in for Steam writes what the game would, good and bad.
$ErrorActionPreference = "Stop"
$root = Join-Path $env:RUNNER_TEMP "simscene"
$win64 = Join-Path $root "game"; $build = Join-Path $root "build"; $saves = Join-Path $root "saves"; $work = Join-Path $root "work"; $tools = Join-Path $root "tools"
$rel = "ue4ss\Mods\E33Coop\dlls"
New-Item -ItemType Directory -Force (Join-Path $win64 $rel), (Join-Path $build $rel), (Join-Path $saves "123"), $work, $tools | Out-Null
Set-Content (Join-Path $win64 "$rel\main.dll") "installed"; Set-Content (Join-Path $build "$rel\main.dll") "test"
Set-Content (Join-Path $saves "123\EXPEDITION_0.sav") "prologue"; New-Item -ItemType Directory -Force (Join-Path $saves "e33coop-test") | Out-Null; Set-Content (Join-Path $saves "e33coop-test\REPEAT.sav") "GVAS"
foreach ($exe in "steam.exe", "SandFall-Win64-Shipping.exe", "fakepeer.exe") { Copy-Item "$env:SystemRoot\System32\PING.EXE" (Join-Path $(if ($exe -eq "fakepeer.exe") { $tools } else { $root }) $exe) }
$steam = Start-Process (Join-Path $root "steam.exe") -ArgumentList "-n", "3000", "127.0.0.1" -PassThru -WindowStyle Hidden
$fake = Join-Path $root "fake-steam.ps1"
@'
$scenario = ($args | Where-Object { "$_" -like "-e33test=*" }) -replace "^-e33test=", ""
$dir = ($args | Where-Object { "$_" -like "-e33run=*" }) -replace "^-e33run=", ""
$sc = Get-Content $scenario -Raw | ConvertFrom-Json
$alone = $sc.name -like "*alone"; $first = $sc.name -notlike "*-*"; $chain = $sc.name -like "everyscene_chain*"
$peer = Get-Content (Join-Path $dir "stand-in.json") -Raw | ConvertFrom-Json
if ($alone -eq [bool]$sc.wait_players) { throw "wait_players in $($sc.name)" }
if ($chain -ne [bool]$peer.scene_along.ahead) { throw "ahead in $($sc.name)" }
if ($chain -and -not $alone -and (@($peer.scene_along.list).Count -ne 3 -or $peer.scene_along.list[2] -ne "")) { throw "list in $($sc.name)" }
if (($sc.name -like "everyscene_film*") -ne ($peer.scene_along.stop."/Game/Cinematics/Lumiere/Act01/TheGommage/MCS_TheGommageP2_PreRender.MCS_TheGommageP2_PreRender" -eq 2.9)) { throw "stop in $($sc.name)" }
$l = New-Object Collections.ArrayList; $script:t = 1000.0
function E($ev, $data, $turn = -1) { $script:t += 1; [void]$l.Add((@{ ts = $script:t; ev = $ev; turn = $turn; data = $data } | ConvertTo-Json -Compress -Depth 5)) }
function Scene($n) { E "tr_scene_on" @{ scene = $n }; 1..3 | ForEach-Object { E "tr_scenes" @{ on = $true; stands_still = $false; waits = $false; level = "L" } }; E "tr_scene_off" @{ scene = $n } }
$live = 400; $ended = $false
for ($i = 0; $i -lt $sc.explore.Count -and -not $ended; $i++) {
    $st = $sc.explore[$i]; E "tr_step" @{ step = $i; do = $st.do }
    if ($st.do -eq "game_action") { $n = ($st.path -split "\.")[-1]; E "tr_game_action" @{ how = "ran" } }
    if ($st.do -eq "change_map" -and $st.level -eq "BoxWithTwo" -and -not $alone) { E "game_message_box" @{ stalled_ms = 2200 }; break }
    if ($st.do -eq "change_map" -and $st.level -eq "NoSuchArea") { 1..200 | ForEach-Object { E "other" @{} }; break }
    if ($st.do -eq "end") { E "tr_result" @{ reason = "explore end" }; $live = 3; break }
    if ($st.do -ne "scenes") { E "tr_step_done" @{ step = $i; do = $st.do }; continue }
    switch -Wildcard ($n) {
        "Nothing" { }
        "EvequeIntro" { if (-not $env:SIM_NONE) { Scene $n } }
        "Crashes" { E "tr_scene_on" @{ scene = $n }; $live = 3; $ended = $true }
        "Flaky" { if ($first) { E "tr_scene_on" @{ scene = $n }; $live = 3; $ended = $true } else { Scene $n } }
        "OnlyAlone" { Scene $n; if (-not $alone) { 1..70 | ForEach-Object { E "tr_scenes" @{ on = $false; stands_still = $true; waits = $false; level = "L" } }; $ended = $true } }
        "Waits" { E "coop_scene_wait" @{ on = $true }; if (-not $alone) { E "coop_scene_wait" @{ on = $false; waited_s = 45.1; timeout = $true } }; Scene $n }
        "Two" { Scene "One"; Scene "Two" }
        "Fight" { Scene $n; E "coop_turn_begin" @{} 1; $ended = $true }
        default { Scene $n }
    }
    if (-not $ended) { E "tr_hero_bodies" @{ same = "played"; new = $(if ($n -eq "Good3") { "Lune" } else { "" }); gone = ""; came = ""; area_same = $true }; E "tr_step_done" @{ step = $i; do = "scenes"; why = "done" } }
}
[IO.File]::WriteAllLines((Join-Path $dir "e33coop-x.jsonl"), [string[]]$l)
Set-Content (Join-Path $env:SIM_SAVES "123\EXPEDITION_0.sav") "changed by the game"
Start-Process (Join-Path $PSScriptRoot "SandFall-Win64-Shipping.exe") -ArgumentList "-n", "$live", "127.0.0.1" -WindowStyle Hidden
'@ | Set-Content $fake
$list = Join-Path $root "list.json"
function C($n, $level = "A", $kind = "scene") { @{ name = $n; kind = $kind; level = $level; path = "/Game/$n.$n" } }
function Save-List($scenes, $story) { [IO.File]::WriteAllText($list, (@{ scenes = @($scenes); story = @($story) } | ConvertTo-Json -Depth 5)) }
$env:SIM_SAVES = $saves
$wrong = 0
$later = "HKCU:\Software\Microsoft\Windows\CurrentVersion\RunOnce"
function Check($ok, $text) { Write-Host "$(if ($ok) { 'OK ' } else { 'WRONG' }) $text"; if (-not $ok) { $script:wrong++ } }
function Run-It([string[]]$more) { & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "every-scene-test.ps1") -Build $build -Tools $tools -Win64 $win64 -Saves $saves -Work $work -SteamExe $fake -Pace 0.05 @more *>&1 | Out-String }
function Test-Back {
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "installed") "the installed build is back"
    Check ((Get-Content (Join-Path $saves "123\EXPEDITION_0.sav")) -eq "prologue" -and -not (Test-Path (Join-Path $saves "e33coop-test\everyscene.sav"))) "the saves are back"
    Check (-not (Get-ItemProperty $later).E33TestPutBack) "nothing is left for the next sign-in"
}
try {
    Save-List @((C "Good1"), (C "TheGommage_P2"), (C "Two" "B"), (C "Good3" "B")) @((C "Fight" "B" "story"), (C "Nothing" "B" "story"))
    $out = Run-It @("-List", $list); Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -notmatch "BAD") "a good night ends with True"
    Check ($out -match "Cutscenes, skipped: 4 of 4" -and $out -match "Films, paused and then skipped: 1 of 1" -and $out -match "Steps of the story: 1 of 2" -and $out -match "the next one, she is there first: 1 of 1" -and $out -match "watched to the end \(without the credits\): 4 of 4") "all five parts ran"
    Check ($out -match "without a change of area: 1 of 4" -and $out -match "Good3: new Lune") "new bodies are counted"
    Test-Back
    Save-List @((C "Good1"), (C "Crashes"), (C "Flaky"), (C "OnlyAlone"), (C "Waits" "B"), (C "Nothing" "B"), (C "Lost1" "NoSuchArea"), (C "Lost2" "NoSuchArea"), (C "Lost3" "NoSuchArea"), (C "Last" "B")) @()
    $out = Run-It @("-List", $list, "-Parts", "skip"); Write-Host $out
    Check ($out.TrimEnd().EndsWith("False")) "a bad night ends with False"
    Check ($out -match "BAD works alone and not with two: OnlyAlone: stuck" -and $out -match "BAD works alone and not with two: Waits: wait, waited 45\.1 s in vain") "the mod's own faults"
    Check ($out -match "BAD only on the second try: Flaky: crash") "the one that came on the second try"
    Check ($out -match "needs its place in the story: Crashes" -and $out -match "needs its place in the story: Nothing") "those that don't work alone either"
    Check ($out -match "not tried: Lost3" -and $out -match "Last: ok") "an area that doesn't load is left out, and the last one still comes"
    Test-Back
    Save-List @((C "EvequeIntro"), (C "Good1")) @()
    $out = Run-It @("-List", $list, "-Parts", "first,skip"); Write-Host $out
    Check ($out.TrimEnd().EndsWith("True") -and $out -match "1 of 1 cutscenes started" -and $out -match "Cutscenes, skipped: 2 of 2") "goes on by itself after the first ones"
    $env:SIM_NONE = "1"; $out = Run-It @("-List", $list); $env:SIM_NONE = ""; Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and $out -match "the test stops here" -and $out -notmatch "Every cutscene") "stops when none of the first ones starts"
    Test-Back
    Save-List @((C "SMStart" "BoxWithTwo")) @((C "story-MeetingRealRenoir" "B" "story"), (C "story-RedAndWhiteTree" "B" "story"))
    $out = Run-It @("-List", $list, "-Parts", "camp"); Write-Host $out
    Check ($out.TrimEnd().EndsWith("False") -and $out -match "BAD camp-1: CRASH" -and $out -match "BAD camp-2: CRASH" -and $out -match "camp-alone: came through" -and $out -notmatch "Every cutscene") "an error box of the game is a crash"
    Test-Back
    # the PC goes off in the middle
    Save-List @(C "OnlyAlone") @()
    $p = Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot "every-scene-test.ps1"), "-Build", $build, "-Tools", $tools, "-Win64", $win64, "-Saves", $saves, "-Work", $work, "-SteamExe", $fake, "-List", $list, "-Pace", "1"
    for ($i = 0; $i -lt 90 -and (Get-Content (Join-Path $saves "123\EXPEDITION_0.sav")) -eq "prologue"; $i++) { Start-Sleep 1 }
    Stop-Process -Id $p.Id -Force; Get-Process "SandFall-Win64-Shipping", "fakepeer" -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 2
    Check ((Get-Content (Join-Path $win64 "$rel\main.dll")) -eq "test") "cut off: the test's build is still there"
    $own = Join-Path $saves "123\EXPEDITION_1.sav"; Set-Content $own "played later"
    $cmd = (Get-ItemProperty $later).E33TestPutBack; Write-Host $cmd
    Check ($cmd.Length -lt 260) "short enough for Windows: $($cmd.Length)"
    cmd /c $cmd; Remove-ItemProperty $later "E33TestPutBack"
    Check ((Get-Content $own) -eq "played later") "a save that is new since then stays"
    Test-Back
} finally { Stop-Process -Id $steam.Id -Force -ErrorAction SilentlyContinue; Get-Process "SandFall-Win64-Shipping" -ErrorAction SilentlyContinue | Stop-Process -Force }
exit $wrong
