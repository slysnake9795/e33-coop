# Cutscenes for two (D49), on one PC, nothing to press (about 8 minutes, three launches of a new game that saves nothing).
#   powershell -ExecutionPolicy Bypass -File prologue-test.ps1 -Build "...\build-NN" -FakePeer "...\fakepeer.exe"
# A stand-in (fakepeer.exe) is the other player in the opening. What it does in each launch is in the folder scenes:
#   host    the game hosts. First somebody with another build knocks and has to be turned away. Then the stand-in joins, loads late, pauses, and finishes later.
#   join    the game joins the stand-in, which is at the opening first, pauses, and finishes first.
#   silent  the stand-in never says where it is, like an older build: the game may not stand at a black picture for long.
# The saves and the installed build are put back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$FakePeer,
    [int]$TimeoutSec = 240,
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
foreach ($f in $dll, $new, $Saves, $FakePeer) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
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
function Say($ok, $text) { $line = "$(if ($ok) { 'OK ' } else { $script:good = $false; 'BAD' }) $text"; Write-Host "   $line"; Add-Content (Join-Path $batch "results.txt") $line }
function Stop-All {
    foreach ($p in $script:peers) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
    $script:peers = @()
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Process -Name $proc -Force; Start-Sleep 6 }   # let Steam notice
}
function Start-Peer($dir, $script, [string[]]$net) {
    $p = Start-Process $FakePeer -PassThru -WindowStyle Hidden -ArgumentList (@("scenes") + $net + @("--script", "`"$(Join-Path $PSScriptRoot "scenes/$script.json")`"", "--timeout", "$TimeoutSec", "--end-after", "120", "--log", "`"$(Join-Path $dir "$script.jsonl")`""))
    $script:peers += $p
    $p
}
function Get-Events($file, $names) {
    if (-not (Test-Path $file)) { return @() }
    @(Select-String -LiteralPath $file -Pattern "`"ev`":`"($names)`"" | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json })
}
function Start-One($r) {
    $t0 = Get-Date
    $dir = Join-Path $batch $r.name
    New-Item -ItemType Directory -Force $dir | Out-Null
    $pair = @{ do = "scene_pair"; timeout = 200 }
    if ($r.name -eq "silent") { $pair.until = "plays" }
    $sc = [ordered]@{ name = "scenes_$($r.name)"; new_game = -not $r.client; join = [bool]$r.client; wait_players = 1; timeout_s = $TimeoutSec; actions = @(@{ type = "attack" }); defense = @("fail")
        explore = @($pair, @{ do = "end" }) }
    $sc.launch_args = if ($r.client) { @("-e33role=client", "-e33connect=127.0.0.1:7777", "-e33join=1", "-e33updates=off") } else { @("-e33role=host", "-e33port=7777", "-e33updates=off") }
    $scenario = Join-Path $dir "scenario.json"
    [IO.File]::WriteAllText($scenario, ($sc | ConvertTo-Json -Depth 8))
    if ($r.client) { $peer = Start-Peer $dir "early-host" @("--port", "7777") }
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    if ($r.name -eq "host") {
        $old = Start-Peer $dir "old-build" @("--connect", "127.0.0.1:7777")
        while (-not (Get-Events (Join-Path $dir "old-build.jsonl") "done") -and -not $old.HasExited -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1 }
        if (-not $old.HasExited) { Stop-Process -Id $old.Id -Force -ErrorAction SilentlyContinue }
        $peer = Start-Peer $dir "late-joiner" @("--connect", "127.0.0.1:7777")
    } elseif (-not $r.client) { $peer = Start-Peer $dir "silent" @("--connect", "127.0.0.1:7777") }
    $log = $null; $ready = $false
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec + 60) {
        Start-Sleep 2
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if ($log -and -not $ready) { try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"coop_sequence_started"' -Quiet } catch { } }
        if ($ready) { Save-Picture $dir }
        if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { Start-Sleep 5; break }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Say $false "the game was still open (crash or timeout), closed it" }
    Stop-All
    Start-Sleep 6
    Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Say $false "the game crashed, crash file copied" }
    if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
    if (-not $log) { throw "the mod wrote no log" }
    $ev = Get-Events $log.FullName "tr_scene_pair|tr_scene_at|coop_scene_wait|coop_scene_ahead|coop_barrier_hold|coop_barrier_release|coop_scene_still"
    $look = @{}
    $ev | Where-Object { $_.ev -eq "tr_scene_pair" } | ForEach-Object { $look[$_.data.what] = $_ }
    $start = $ev | Where-Object { $_.ev -eq "coop_scene_wait" -and $_.data.scene -eq "MyFlowerP1" -and -not $_.data.on } | Select-Object -First 1
    $title = $ev | Where-Object { $_.ev -eq "coop_scene_wait" -and $_.data.scene -eq "PrologueTitle" -and -not $_.data.on } | Select-Object -First 1
    if ($r.name -eq "silent") {
        Say ($look.plays -and $start -and $start.data.waited_s -gt 5 -and $start.data.waited_s -lt 25) "the opening goes on without her after $([math]::Round($start.data.waited_s, 1)) s"
        return
    }
    $him = Get-Events (Join-Path $dir "$(if ($r.client) { 'early-host' } else { 'late-joiner' }).jsonl") "step|done"
    $done = $him | Where-Object { $_.ev -eq "done" } | Select-Object -Last 1
    if ($r.name -eq "host") {
        Say (Get-Events (Join-Path $dir "old-build.jsonl") "done" | Where-Object { $_.data.ok }) "another build is turned away"
        $held = @($ev | Where-Object { $_.ev -eq "tr_scene_at" -and $_.data.part -eq 0 -and $_.data.waits } | ForEach-Object { $_.data.at } | Measure-Object -Maximum).Maximum
        Say ($start -and $start.data.waited_s -gt 9 -and $start.data.waited_s -lt 20 -and -not $start.data.timeout -and $held -lt 1) "the opening waits until she has loaded: $([math]::Round($start.data.waited_s, 1)) s at the first picture"
    } else { Say ($look.plays -and (-not $start -or $start.data.waited_s -lt 3)) "the opening starts at once, she is there already" }
    $on = $ev | Where-Object { $_.ev -eq "coop_scene_ahead" -and $_.data.on -and $_.data.paused } | Select-Object -First 1
    $off = $ev | Where-Object { $on -and $_.ev -eq "coop_scene_ahead" -and -not $_.data.on -and $_.ts -gt $on.ts } | Select-Object -First 1
    Say ($off -and $off.data.waited_s -gt 4 -and $off.data.waited_s -lt 12) "she pauses, yours waits: $([math]::Round($off.data.waited_s, 1)) s, then goes on"
    Say ($done -and $done.data.game_ahead_s -lt 2 -and $done.data.game_behind_s -lt 2) "the same picture all the time: at most $([math]::Round([math]::Max([double]$done.data.game_ahead_s, [double]$done.data.game_behind_s), 1)) s apart"
    $pausedAt = @($ev | Where-Object { $_.ev -eq "tr_scene_at" -and $_.data.part -eq 3 -and $_.data.paused })
    Say ($look.own_pause -and $pausedAt.Count -gt 4) "you pause, and she is told"
    $wish = if ($look.wants_skip -and $look.skipped) { $look.skipped.ts - $look.wants_skip.ts } else { -1 }
    if ($r.client) { Say ($wish -ge 0 -and $wish -lt 4) "her wish alone skips nothing, with yours it does: after $([math]::Round($wish, 1)) s" }
    else { Say ($wish -gt 4 -and $wish -lt 15) "your wish alone skips nothing, with hers it does: after $([math]::Round($wish, 1)) s" }
    $hold = $ev | Where-Object { $_.ev -eq "coop_barrier_release" } | Select-Object -Last 1
    if ($r.client) { Say ($look.title_over -and -not $hold) "she is through first, you don't wait" }
    else {
        Say ($title -and $title.data.waited_s -gt 5 -and $title.data.waited_s -lt 14) "the title waits for her: $([math]::Round($title.data.waited_s, 1)) s"
        Say ($look.title_over -and $hold -and $hold.data.waited_s -gt 3 -and $hold.data.waited_s -lt 12 -and -not $hold.data.timeout) "you are through first and wait for her: $([math]::Round($hold.data.waited_s, 1)) s"
    }
    Say ($done -and $done.data.ok) "she got through: $($done.data.steps) of $($done.data.of) steps"
}
$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-prologue"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$was = $null
$peers = @()
$back = $false
$savesOk = $false
$good = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    Copy-Item $Saves (Join-Path $safe "saves") -Recurse   # before the game starts
    $was = Get-Files (Join-Path $safe "saves")
    $good = $true
    Write-Host "The game starts three times, plays the opening and closes by itself. Hands off for about 8 minutes."
    $runs = @(
        @{ name = "host"; text = "You host, she loads late" }
        @{ name = "join"; text = "You join, she is there first"; client = $true }
        @{ name = "silent"; text = "She never says where she is" })
    foreach ($r in $runs) {
        Write-Host "$($r.text):"
        try { Start-One $r } catch { Say $false "this launch stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))" }
        Stop-All
    }
} catch {
    $good = $false
    Write-Host "BAD the script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-All
    Start-Sleep 2
    if (Test-Path $keep) {
        Copy-Item $keep $dll -Force
        $back = (Get-FileHash $dll).Hash -eq $before
        if ($back) { Remove-Item $keep }
    } else { $back = (Get-FileHash $dll).Hash -eq $before }
    if ($was) {
        try {
            $now = Get-Files $Saves
            $changed = @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            $extra = @($now.Keys | Where-Object { -not $was.ContainsKey($_) })
            foreach ($f in $changed) { $to = Join-Path $Saves $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Copy-Item (Join-Path $safe "saves/$f") $to -Force }
            foreach ($f in $extra) { $to = Join-Path "$safe-new" $f; New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null; Move-Item (Join-Path $Saves $f) $to -Force }
            $now = Get-Files $Saves
            $savesOk = $now.Count -eq $was.Count -and -not @($was.Keys | Where-Object { $now[$_] -ne $was[$_] })
            Write-Host "Saves: $($was.Count) files, $($changed.Count) changed and put back, $($extra.Count) new ones moved out. A copy of all is in $safe"
        } catch { Write-Host "BAD could not check the saves: $($_.Exception.Message). The copy is in $safe" }
    } else { $savesOk = $true }   # nothing was started
}
$zip = "$batch.zip"
for ($i = 1; $i -le 10; $i++) {
    try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
    catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back and your saves are as they were: $($back -and $savesOk)"
Write-Host "Everything OK (False here: send the zip all the same): $($back -and $savesOk -and $good)"
Write-Host ($back -and $savesOk -and $good)
