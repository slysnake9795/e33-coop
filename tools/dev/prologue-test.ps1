# Cutscenes for two, what the game itself does (D49), on one PC, nothing to press (about 3 minutes, one launch).
#   powershell -ExecutionPolicy Bypass -File prologue-test.ps1 -Build "...\build-NN"
# Starts a new game that saves nothing. In its opening: does the cutscene stand still while the game is paused, does it go on afterwards, is a skip
# refused while the other player still watches, and does it work once both want it.
# The saves and the installed build are put back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [int]$TimeoutSec = 300,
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
foreach ($f in $dll, $new, $Saves) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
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
$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-prologue"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$was = $null
$back = $false
$savesOk = $false
$good = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $dir = Join-Path $batch "opening"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $sc = [ordered]@{ name = "prologue_opening"; new_game = $true; wait_players = 0; timeout_s = $TimeoutSec; actions = @(@{ type = "attack" }); defense = @("fail")
        launch_args = @("-e33role=host", "-e33port=7777", "-e33updates=off"); explore = @(@{ do = "scene_check"; timeout = 90 }, @{ do = "end" }) }
    $scenario = Join-Path $dir "scenario.json"
    [IO.File]::WriteAllText($scenario, ($sc | ConvertTo-Json -Depth 8))
    Copy-Item $Saves (Join-Path $safe "saves") -Recurse   # before the game starts
    $was = Get-Files (Join-Path $safe "saves")
    Write-Host "The game starts, begins a new game and closes by itself. Hands off for about 3 minutes."
    $t0 = Get-Date
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
    $log = $null; $ready = $false
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec + 60) {
        Start-Sleep 2
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if ($log -and -not $ready) { try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"coop_sequence_started"' -Quiet } catch { } }
        if ($ready) { Save-Picture $dir }
        if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { Start-Sleep 5; break }
    }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "BAD still open (crash or timeout), closing it"; Stop-Process -Name $proc -Force }
    Start-Sleep 6   # let Steam notice
    Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Write-Host "BAD the game crashed, crash file copied" }
    if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
    if (-not $log) { throw "the mod wrote no log" }
    $looks = @{}
    foreach ($l in @(Select-String -Path $log.FullName -Pattern '"ev":"tr_scene_check"' | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") })) { $d = ($l | ConvertFrom-Json).data; $looks[$d.what] = $d }
    function Say($ok, $text) { $line = "$(if ($ok) { 'OK ' } else { $script:good = $false; 'BAD' }) $text"; Write-Host "   $line"; Add-Content (Join-Path $batch "results.txt") $line }
    $good = $true
    Say ($looks.Count -eq 6) "the test went through to its end: $($looks.Count) of 6 looks"
    Say ($looks.running.moved_s -gt 2) "the opening plays: $($looks.running.moved_s) s in 4 s"
    Say ($looks.game_paused -and $looks.game_paused.moved_s -ge 0 -and $looks.game_paused.moved_s -lt 0.3 -and $looks.game_paused.playing) "it stands still while the game waits: $($looks.game_paused.moved_s) s"
    Say ($looks.running_again.moved_s -gt 2) "it goes on afterwards: $($looks.running_again.moved_s) s"
    Say ($looks.skip_refused.playing) "a skip is refused while the other player watches"
    Say ($looks.skip_allowed -and (Select-String -Path $log.FullName -Pattern '"ev":"coop_sequence_finished"' -Quiet)) "a skip works when both want it"
} catch {
    $good = $false
    Write-Host "BAD the script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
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
