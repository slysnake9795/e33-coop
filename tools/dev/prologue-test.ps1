# Can a second player be Maelle, or Sophie, in the prologue? Asks the game itself, on one PC, nothing to press (about 3 minutes, two launches).
#   powershell -ExecutionPolicy Bypass -File prologue-test.ps1 -Build "...\build-NN"
# Uses a copy of the newest save, which has to be from the prologue (the city of Lumiere). Each launch takes one of the two: who stands around, does the
# game know the hero, does the player's body turn into them and walk, and does the game make a body for them beside Gustave, for the other PC.
# The saves and the installed build are put back at the end, also after an error or Ctrl+C.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [string]$Heroes = "Maelle,Sophie",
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
$mine = Get-ChildItem $Saves -Recurse -File -Filter "EXPEDITION_*.sav" | Where-Object { $_.BaseName -match '^EXPEDITION_\d+$' -and $_.FullName -notmatch 'e33coop|saves-backup' } |
    Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $mine) { Stop-Here "no save of yours found in $Saves" }
Write-Host "Using a copy of your newest save, $($mine.BaseName) from $($mine.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))."

$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-prologue"
$batch = Join-Path $Work $name
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $safe | Out-Null
$world = Join-Path $safe "world.sav"
Copy-Item $mine.FullName $world
$was = $null
$back = $false
$savesOk = $false
function Step($op, $more = @{}) { $h = @{ do = "hero_walk"; op = $op }; foreach ($k in $more.Keys) { $h[$k] = $more[$k] }; $h }
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    foreach ($hero in $Heroes.Split(",")) {
        $dir = Join-Path $batch $hero
        New-Item -ItemType Directory -Force $dir | Out-Null
        $walk = @{ do = "move"; dir = @(1, 0); s = 3 }
        $steps = @(@{ do = "wait_world"; s = 3; timeout = 150 }, (Step "people" @{ why = "start" }), (Step "add" @{ hero = $hero }), (Step "watch" @{ s = 1 }),
            (Step "as" @{ hero = $hero }), (Step "watch" @{ s = 4 }), $walk, (Step "people" @{ why = "as" }),
            (Step "as" @{ hero = "Frey" }), (Step "watch" @{ s = 2 }), (Step "team" @{ heroes = "Frey,$hero" }), (Step "watch" @{ s = 4 }),
            (Step "body" @{ hero = $hero }), (Step "watch" @{ s = 4 }), (Step "people" @{ why = "beside" }), @{ do = "end" })
        $sc = [ordered]@{ name = "prologue_$hero"; save = "e33coop-test/PROLOGUE"; timeout_s = $TimeoutSec; actions = @(@{ type = "attack" }); defense = @("fail")
            launch_args = @("-e33updates=off"); explore = $steps }
        $scenario = Join-Path $dir "scenario.json"
        [IO.File]::WriteAllText($scenario, ($sc | ConvertTo-Json -Depth 8))
        if (-not $was) {
            Copy-Item $Saves (Join-Path $safe "saves") -Recurse   # before the game starts; the first launch's save is a copy, autosave is off in tests
            $was = Get-Files (Join-Path $safe "saves")
        }
        $test = Join-Path $Saves "e33coop-test"
        New-Item -ItemType Directory -Force $test | Out-Null
        Copy-Item $world (Join-Path $test "PROLOGUE.sav") -Force
        Write-Host "Launch '$hero'. It loads and plays by itself, hands off for about a minute and a half."
        $t0 = Get-Date
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
        $log = $null; $ready = $false
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec + 60) {
            Start-Sleep 2
            if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
            if ($log -and -not $ready) { try { $ready = Select-String -Path $log.FullName -Pattern '"ev":"fl_people"' -Quiet } catch { } }
            if ($ready) { Save-Picture $dir }
            if (Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }) { Start-Sleep 5; break }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "BAD still open (crash or timeout), closing it"; Stop-Process -Name $proc -Force }
        Start-Sleep 6   # let Steam notice
        Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 } | ForEach-Object { Copy-Item $_.FullName $dir; Write-Host "BAD the game crashed, crash file copied" }
        if (-not $log) { $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1 }
        if (-not $log) { Write-Host "BAD the mod wrote no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        $people = @(& $ev '"ev":"fl_people"')
        $start = $people | Where-Object { $_.data.why -eq "start" } | Select-Object -First 1
        $as = $people | Where-Object { $_.data.why -eq "as" } | Select-Object -First 1
        $added = @(& $ev '"ev":"fl_be"') | Where-Object { $_.data.add } | Select-Object -First 1
        $body = @(& $ev '"ev":"fl_body"') | Select-Object -First 1
        Write-Host "   $(if ($start -and $start.data.level -like '*Lumiere*') { 'OK ' } else { 'BAD' }) in the prologue's city: $($start.data.level), team: $($start.data.team)"
        Write-Host "       the game has $hero as a hero: $([bool]$added.data.ok) $($added.data.err)"
        Write-Host "       your body: $($start.data.looks_like) before, $($as.data.looks_like) as $hero"
        Write-Host "       a body for $hero beside Gustave: found $([bool]$body.data.found), shown $([bool]$body.data.shown)"
        Write-Host "   $(if ($people.Count -eq 3) { 'OK ' } else { 'BAD' }) the test went through to its end: $($people.Count) of 3 looks"
    }
} catch {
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
Write-Host ($back -and $savesOk)
