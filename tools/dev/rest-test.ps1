# A rest at an expedition flag counts for both players, docs/DECISIONS.md D67. One launch, about 4 minutes, everything by itself. The game hosts, fakepeer.exe is the other player.
#   1. Both fight the closest enemy. In turn 2 the other player rests: once the fight is over, the area has to be reset here.
#   2. Heroes at half health and one healing item of each kind gone, then a rest here: the other player has to hear of it.
#   3. The other player rests: everyone is healed here and the items are refilled.
# Three beeps at the end, whatever happened. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C.
# Works on the copy REPEAT.sav, and puts all saves back as they were.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [int]$LimitSec = 900,
    [int]$SettleSec = 8,
    [string]$Win64 = "",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
. (Join-Path $PSScriptRoot "second-pc/common.ps1")
function Beep-End { try { 1..3 | ForEach-Object { [Console]::Beep(1000, 500); Start-Sleep -Milliseconds 200 } } catch { } }   # Dan, 2027-01-01: every test
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; Beep-End; exit 1 }
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Stop-Here "open Steam first." }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Here "save and close the game first." }
if ($Work -match '\s') { Stop-Here "-Work must not contain spaces ($Work)." }
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Stop-Here "Expedition 33 was not found on this PC." }
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"   # same name as in the other test scripts: each of them puts back what another one left
foreach ($f in $dll, $new, (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
$fakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $fakePeer) { Stop-Here "fakepeer.exe not found in $Tools" }
$peer = $null
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}
function Save-Picture($dir) {
    try {
        $png = Join-Path $dir "tmp.png"
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}
$script:badLines = 0
function Look($ok, $text) { if (-not $ok) { $script:badLines++ }; Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
$attack = @{ type = "attack"; combo = @("perfect", "success") }
$scenario = [ordered]@{
    name = "rest_shared"; save = "e33coop-test/REPEAT"; close_pause = $true; wait_players = 1; launch_args = @("-e33role=host", "-e33port=7777", "-e33seed=1234", "-e33updates=off")
    actions = @($attack); defense = @("parry"); immortal_heroes = $true
    action_delay_s = 1.0; combo_auto_success = 0; max_turns = 60; timeout_s = $LimitSec - 60; expect = @{ battle_end = "any" }
    explore = @(
        @{ do = "wait_join"; players = 1; timeout = 300 }, @{ do = "wait"; s = 5 },
        @{ do = "world_battle"; players = 1; timeout = 90 }, @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 6 },
        @{ do = "tire" }, @{ do = "wait"; s = 3 },
        @{ do = "call_fn"; target = "gi"; fn = "ResetStateByRestPointUsed" }, @{ do = "wait"; until = "rests_applied"; is = ">=2"; timeout = 30; soft = $true },
        @{ do = "wait"; s = 4 }, @{ do = "end" })
}
$other = [ordered]@{
    player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true
    actions = @($attack); defense_turns = @(, @("parry"))
    steps = @(@{ wait = "turn"; n = 2; after_s = 0.5; do = "rest" }, @{ wait = "rest"; after_s = 3; do = "rest" })
}
$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-rest")
$dir = Join-Path $batch "look"
$safe = Join-Path $batch "saves"
New-Item -ItemType Directory -Force $dir | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false; $same = $false
try {
    Copy-Item $Saves $safe -Recurse
    $files = Get-Files $Saves
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    Save-Json (Join-Path $dir "scenario.json") $scenario
    Save-Json (Join-Path $dir "stand-in.json") $other
    $peer = Start-Process $fakePeer -PassThru -WindowStyle Hidden -ArgumentList @("client", "--connect", "127.0.0.1:7777", "--script", "`"$(Join-Path $dir 'stand-in.json')`"",
        "--timeout", "$LimitSec", "--log", "`"$(Join-Path $dir 'stand-in.jsonl')`"", "--save-out", "`"$(Join-Path $safe 'sent.sav')`"")
    Write-Host "Rest: about 4 minutes by itself, hands off. Three beeps when it is over."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$(Join-Path $dir 'scenario.json')" "-e33run=$dir"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { Look $false "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    $shot = Get-Date
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $LimitSec) {
        Start-Sleep 1
        if (((Get-Date) - $shot).TotalSeconds -ge 4) { Save-Picture $dir; $shot = Get-Date }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $LimitSec s, closing it."; Stop-Process -Name $proc -Force }
    Start-Sleep $SettleSec
    $res = Join-Path $dir "result.json"
    if (Test-Path $res) { Write-Host "   ended: $((Get-Content $res -Raw | ConvertFrom-Json).reason)" }
    else {
        $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
        $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
        Look $false "no result (crash, freeze or closed by hand). Crash files copied: $($dmp.Count)"
    }
    $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
    if ($log) {
        $ev = { param($p, $f = $log.FullName) if (Test-Path $f) { Select-String -LiteralPath $f -Pattern "`"ev`":`"$p`"" | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { ($_ | ConvertFrom-Json).data } } }
        Look (@(Select-String -LiteralPath $log.FullName -Pattern '"ev":"tr_explore_resume"').Count -ge 1) "the two players beat an enemy"
        $area = @(& $ev "coop_rest_area"); $team = @(& $ev "coop_rest_team")
        $late = @($area | Where-Object { $_.ok -and $_.waited_s -gt 1 -and $_.beaten_before -ge 1 -and $_.beaten -eq 0 })
        Look ($late.Count -ge 1) "the other one rested during the fight: right after it, the beaten enemies came back here"
        Look (@(& $ev "rest_received" (Join-Path $dir "stand-in.jsonl")).Count -eq 1) "a rest here reached the other player"
        $tired = @(& $ev "tr_tired") | Select-Object -Last 1; $last = $team | Select-Object -Last 1
        $second = $tired -and $team.Count -ge 2 -and $last.ok
        Look ($second -and $last.health_before -eq $tired.health -and $last.health -ne $tired.health) "the other one rested: everyone here was healed ($($last.health_before) -> $($last.health))"
        $took = @("$($tired.took)".Split(",") | Where-Object { $_ })
        $gone = @($took | Where-Object { "$($last.items)".Split(",") -notcontains "item:$_=1" })
        Look ($second -and $took.Count -ge 1 -and $gone.Count -eq 0) "the healing items that were used up came back, as they should (used: $($tired.took); back: $($last.items))"
    } else { Look $false "no log" }
} catch {
    $script:badLines++
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
    if ($files) {   # only what this run changed; files that it added go
        $now = Get-Files $Saves
        foreach ($f in $files.Keys) { if ($now[$f] -ne $files[$f]) { Copy-Item -LiteralPath (Join-Path $safe $f) -Destination (Join-Path $Saves $f) -Force } }
        foreach ($f in @($now.Keys | Where-Object { -not $files.ContainsKey($_) })) { Remove-Item -LiteralPath (Join-Path $Saves $f) }
        $now = Get-Files $Saves
        $same = $now.Count -eq $files.Count -and -not @($files.Keys | Where-Object { $now[$_] -ne $files[$_] }).Count
    }
}
try { Stop-Transcript | Out-Null } catch { }
$zip = "$batch.zip"
$parts = @(Get-ChildItem $batch | Where-Object { $_.Name -ne "saves" } | ForEach-Object { $_.FullName })
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path $parts -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back. Your saves are as before: $same"
Write-Host "Looks that went wrong: $script:badLines"
Write-Host ($back -and $same -and $script:badLines -eq 0)
Beep-End
