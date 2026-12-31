# The person travels their own level as the second player, Lune, by hand: a copy of their newest save, no test mode, no special keys, no script.
#   powershell -ExecutionPolicy Bypass -File play-along.ps1 -Build "...\build-NN" -FakePeer "...\fakepeer.exe"
# A stand-in (fakepeer.exe) is the host: it sends the copy of the save, leads as Gustave and does everything Lune did, some seconds later, so that
# climbing, ropes and grapples of the other hero can be seen too. Items, talks, cutscenes, the camp and ways out work for Lune as in a real session.
# Fights don't: only a real host's game can run one. So enemies leave Lune alone. A fight begun anyway ends after about 15 seconds, with the copy
# of the save loaded again.
# The game closes only by hand. Then the saves and the installed build are put back as they were and the logs are zipped.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$FakePeer,
    [double]$Behind = 4,
    [string]$Win64 = "",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "second-pc/common.ps1")
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Stop-Here "open Steam first." }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Here "save and close the game first." }
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Stop-Here "Expedition 33 was not found on this PC." }
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"   # same name as in the test scripts: each of them puts back what another one left
$logs = Join-Path $Win64 "ue4ss\Mods\E33Coop\logs"
foreach ($f in $dll, $new, $FakePeer) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
if (Test-Path (Join-Path $Win64 "ue4ss\Mods\E33Coop\remotetest.txt")) { Stop-Here "there is a remotetest.txt in the mod's folder." }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

Backup-Saves
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}
$copy = Get-ChildItem ([Environment]::GetFolderPath("MyDocuments")) -Directory -Filter "E33 save backup *" | Sort-Object Name | Select-Object -Last 1
$src = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames"
if (-not (Test-Path $src)) { Stop-Here "no saves found in $src" }
$src = (Get-Item $src).FullName.TrimEnd('\', '/')
if (-not $copy -or @(Get-ChildItem $copy.FullName -Recurse -File).Count -ne @(Get-ChildItem $src -Recurse -File).Count) { Stop-Here "the copy of your saves is not complete, so the game was not started." }

$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-play"
$batch = Join-Path $Work $name
New-Item -ItemType Directory -Force $batch | Out-Null
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $safe | Out-Null
$mine = Get-ChildItem $src -Recurse -File -Filter "EXPEDITION_*.sav" | Where-Object { $_.BaseName -match '^EXPEDITION_\d+$' -and $_.FullName -notmatch 'e33coop|saves-backup' } |
    Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $mine) { Stop-Here "no save of yours found in $src" }
$world = Join-Path $safe "world.sav"
Copy-Item $mine.FullName $world
Write-Host "Using a copy of your newest save, $($mine.BaseName) from $($mine.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))."
$peer = $null
$was = $null
$savesOk = $true
$back = $false
$log = $null
$t0 = Get-Date
$joined = $false
$told = $false
function Has($pattern) { try { [bool](Select-String -LiteralPath $script:log.FullName -Pattern $pattern -Quiet) } catch { $false } }
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $peer = Start-Process $FakePeer -PassThru -WindowStyle Hidden -ArgumentList @("host", "--port", "7777", "--serve", "1", "--echo", "$Behind", "--snapshot", "`"$world`"",
        "--timeout", "36000", "--log", "`"$(Join-Path $batch "stand-in.jsonl")`"")
    Start-Sleep 3
    if ($peer.HasExited) { throw "the stand-in stopped at once: $(Get-Content (Join-Path $batch 'stand-in.jsonl') -ErrorAction SilentlyContinue | Select-String '"ev":"error"' | Select-Object -Last 1)" }
    Write-Host "Starting the game. It goes into your level by itself, don't load a save in the menu."
    & $SteamExe -applaunch 1903340 "-e33role=client" "-e33connect=127.0.0.1:7777" "-e33join=1" "-e33freefights=0" "-e33climblook=1" "-e33updates=off"
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 180) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { throw "the game did not start in 3 minutes. Is Steam asking you to confirm something?" }
    # Now, and not earlier: Steam may bring saves from its cloud just before the game starts.
    Copy-Item $src (Join-Path $safe "saves") -Recurse
    $was = Get-Files (Join-Path $safe "saves")
    while (Get-Process $proc -ErrorAction SilentlyContinue) {
        Start-Sleep 3
        if (-not $log) { $log = Get-ChildItem $logs -Recurse -Filter "e33coop-*.jsonl" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | Sort-Object LastWriteTime | Select-Object -Last 1 }
        if (-not $log) { continue }
        if (-not $joined -and (Has '"ev":"coop_joined"')) { $joined = $true; Write-Host "You are Lune now. Gustave does what you did $Behind seconds ago. Close the game when you are done." -ForegroundColor Green }
        if (-not $told -and (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })) { $told = $true; Write-Host "The game crashed. Close its error window, then this goes on." -ForegroundColor Yellow }
    }
} catch {
    Write-Host "BAD the script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    if ($peer -and -not $peer.HasExited) { Stop-Process -Id $peer.Id -Force -ErrorAction SilentlyContinue }
    $open = [bool](Get-Process $proc -ErrorAction SilentlyContinue)
    if ($was -and -not $open) {
        try {
            Start-Sleep 2
            $now = Get-Files $src
            $changed = @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            $extra = @($now.Keys | Where-Object { -not $was.ContainsKey($_) })
            foreach ($f in $changed) { $to = Join-Path $src $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe "saves/$f") $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $src $f) $to -Force }
            $now = Get-Files $src
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out"
        } catch { $savesOk = $false; Write-Host "BAD could not check the saves: $($_.Exception.Message). They are in $($copy.FullName)" }
    } elseif ($open) { $savesOk = $false }
    if (Test-Path $keep) {
        for ($i = 1; $i -le 5 -and -not $back; $i++) {
            Start-Sleep 2   # Windows lets go of the file a moment after the game
            try { Copy-Item $keep $dll -Force; $back = (Get-FileHash $dll).Hash -eq $before } catch { }
        }
        if ($back) { Remove-Item $keep } else { Write-Host "BAD your normal build is not back yet, because the game is still open. Close it and paste the same block again." -ForegroundColor Yellow }
    }
}
if ($log) {
    Copy-Item (Split-Path $log.FullName) (Join-Path $batch "game-logs") -Recurse
    $ev = { param($p) @(Select-String -LiteralPath $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
    $mv = @(& $ev '"ev":"hero_moves"' | Where-Object { $_.data.move -eq 0 -or ($_.data.move -ge 4 -and $_.data.move -ne 255) })
    $on = @(& $ev '"ev":"own_move"' | Where-Object { $_.data.on })
    $pl = @(& $ev '"ev":"own_pose"')
    $aired = @(& $ev '"ev":"own_air"')
    $items = @(& $ev '"ev":"coop_interaction"'); $said = @(& $ev '"ev":"coop_dialogue_trigger"'); $cuts = @(& $ev '"ev":"coop_cinematic_trigger"')
    $areas = @(& $ev '"ev":"coop_map_load_end"' | ForEach-Object { $_.data.level } | Select-Object -Unique)
    Write-Host "   $(if ($joined) { 'OK ' } else { 'BAD' }) you got into your level as Lune: $joined"
    Write-Host "       you climbed, pulled up or were carried: $($mv.Count) changes. Gustave was shown doing such a move: $($on.Count) times, falling or jumping: $($aired.Count)"
    Write-Host "       your animations shown on Gustave: $(@($pl | Where-Object { $_.data.ok }).Count) of $($pl.Count), not known there: $(@(& $ev '"ev":"own_pose_unknown"').Count)"
    Write-Host "       things you used: $($items.Count), talks: $($said.Count), cutscenes: $($cuts.Count), areas: $($areas -join ', '), fights begun: $(@(& $ev '"ev":"coop_world_battle_early"').Count)"
} else { Write-Host "BAD the mod wrote no log" }
Get-ChildItem (Join-Path $Win64 "ue4ss") -File -ErrorAction SilentlyContinue | Where-Object { ($_.Name -like "crash_*.dmp" -or $_.Name -eq "UE4SS.log") -and $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $batch }
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "An extra copy of your saves is in: $($copy.FullName)"
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host ($back -and $savesOk)
