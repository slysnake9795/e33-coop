# What the game does when somebody rests at an expedition flag, docs/DECISIONS.md D67. One launch, about 4 minutes, the last half minute by hand:
#   look     by itself: one fight with the closest enemy, one healing item used, both heroes hurt, then the team stands at a flag.
#            By hand: open the flag, rest, leave the menu, press F9. The log then holds every change to health, items and beaten enemies, and the functions behind them.
# Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav. The rest itself
# writes the game's autosave: the saves are put back as they were.
param(
    [Parameter(Mandatory = $true)][string]$Build,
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
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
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
$scenario = [ordered]@{
    name = "rest_look"; save = "e33coop-test/REPEAT"; close_pause = $true; launch_args = @("-e33solo=1", "-e33seed=1234", "-e33updates=off")
    actions = @(@{ type = "attack"; combo = @("perfect", "success") }); defense = @("parry"); immortal_heroes = $true
    action_delay_s = 1.0; combo_auto_success = 0; max_turns = 60; timeout_s = $LimitSec - 60; expect = @{ battle_end = "any" }
    explore = @(
        @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 5 }, @{ do = "rest"; what = "calls" },
        @{ do = "world_battle"; timeout = 90 }, @{ do = "wait_world"; timeout = 90 }, @{ do = "wait"; s = 3 },
        @{ do = "rest"; what = "hurt" }, @{ do = "call_fn"; target = "controller"; fn = "HealParty"; optional = $true }, @{ do = "wait"; s = 3 },
        @{ do = "rest"; what = "hurt" }, @{ do = "to_flag" }, @{ do = "wait"; s = 2 },
        @{ do = "rest"; what = "watch"; timeout = 300; soft = $true; exit_key = $true }, @{ do = "rest"; what = "calls" }, @{ do = "end" })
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
    Write-Host "Rest: about 3 minutes by itself, hands off until this window beeps and says that it is your turn."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$(Join-Path $dir 'scenario.json')" "-e33run=$dir"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { Look $false "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    $shot = Get-Date; $told = $false
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $LimitSec) {
        Start-Sleep 1
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if (-not $told -and $log -and (Select-String -Path $log.FullName -Pattern '"ev":"rest_hooked"' -Quiet)) {
            $told = $true
            try { [Console]::Beep(880, 400); [Console]::Beep(1175, 600) } catch { }
            Write-Host "YOUR TURN: click into the game. Open the flag, choose to rest, leave the menu. Once you stand in the world again, press F9." -ForegroundColor Yellow
        }
        if (((Get-Date) - $shot).TotalSeconds -ge $(if ($told) { 3 } else { 10 })) { Save-Picture $dir; $shot = Get-Date }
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
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") }) }
        Look (@(& $ev '"ev":"rest_calls"').Count -ge 1) "the list of functions was written"
        Look (@(& $ev '"ev":"tr_explore_resume"').Count -ge 1) "one enemy was beaten before the rest"
        Look (@(& $ev '"ev":"rest_changed"' | Where-Object { $_ -match 'hp:' }).Count -ge 1) "the rest healed the heroes"
        Look (@(& $ev '"ev":"rest_changed"' | Where-Object { $_ -match 'item:' }).Count -ge 1) "the rest gave healing items back"
        Write-Host "   lists of beaten enemies changed: $(@(& $ev '"ev":"rest_changed"' | Where-Object { $_ -match 'BattledEnemies' }).Count) time(s)"
    } else { Look $false "no log" }
} catch {
    $script:badLines++
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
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
