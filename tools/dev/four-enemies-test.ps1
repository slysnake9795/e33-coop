# Every normal fight has four enemies, see docs/DECISIONS.md D70. One early fight by itself, one launch, about three minutes: Gustave and Lune alone against SM_Portier*1, which is one Portier in the game.
# Lancelier, Abbest and Volester must join it, stand apart from each other, have their usual strength and all take their turns. The heroes only skip, take every hit and can't die. Ends after Gustave's third turn.
# Three beeps at the end, whatever happens. Puts the test build in the game for the run and the installed one back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [int]$SettleSec = 8,
    [string]$Win64 = "C:\Program Files (x86)\Steam\steamapps\common\Expedition 33\Sandfall\Binaries\Win64",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
$proc = "SandFall-Win64-Shipping"
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-enemies-test"
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
function Beep-End { 1..3 | ForEach-Object { try { [console]::Beep(1000, 500) } catch { }; Start-Sleep -Milliseconds 200 } }
function Stop-Here($text) { Write-Host "STOP: $text"; Beep-End; Write-Host "False"; exit 1 }
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Stop-Here "open Steam first." }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Here "close the game first." }
if ($Work -match '\s') { Stop-Here "-Work must not contain spaces ($Work)." }
foreach ($f in $dll, $new, (Join-Path $Build "$pics\up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav")) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
# Left by a run that was cut off (power, closed window): that file is the real installed build.
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash

function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Save-Picture($dir) {
    try {
        $png = Join-Path $dir "tmp.png"
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        if ($img.Width -gt 1280) {   # smaller zip
            $small = New-Object System.Drawing.Bitmap($img, 1280, [int](1280 * $img.Height / $img.Width))
            $img.Dispose(); $img = $small
        }
        $img.Save((Join-Path $dir ((Get-Date -Format "HHmmss") + ".jpg")), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $img.Dispose()
        Remove-Item $png
    } catch { }   # the game is closing or loading: no picture this time
}
function Say($ok, $text) { Write-Host "   $(if ($ok) { 'OK ' } else { 'BAD' }) $text" }
function New-Scenario {
    [ordered]@{
        name = "four_enemies"; save = "e33coop-test/REPEAT"; party = @("Frey", "Lune"); encounter = "SM_Portier*1"; enemy_level = 3
        expect = @{ battle_end = "any" }; close_pause = $true; action_delay_s = 0.5; timeout_s = 400
        immortal_heroes = $true; hero_hp = 99999; enemy_hp_x = 1; break_after = 99; actions = @(, @{ type = "skip" })
        prep = @{ start = @{ defend = @{ all = @(, "fail") } } }
        done = @{ Frey = 3 }; max_turns = 30; launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1", "-e33platescard=3")
    }
}
# Each turn in a line, then the answers.
function Show-Fight($ev) {
    $all = @(& $ev '"ev":"(tr_turn|balance_[a-z]+|armor_plates|plates_ui)"')
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    $fight = @(& $of "balance_fight"); Say ($fight.Count -and $fight[0].data.heroes -eq 2) "heroes: $(@($fight | ForEach-Object { $_.data.heroes }) -join ', ')"
    $line = @(& $of "balance_lineup"); Say ($line.Count -and $line[0].data.regular -eq 1 -and $line[0].data.extra -eq "SM_Lancelier SM_Abbest SM_Volester") "the game's own enemies: $(@($line | ForEach-Object { $_.data.regular }) -join ', '), joining: $(@($line | ForEach-Object { $_.data.extra }) -join ', ')"
    $extra = @(& $of "balance_extra"); Say ($extra.Count -eq 3 -and -not @($extra | Where-Object { -not $_.data.added }).Count) "put in the arena: $(@($extra | Where-Object { $_.data.added }).Count) of 3"
    $turns = @(& $of "tr_turn"); $foes = @($(if ($turns.Count) { $turns[0].data.state.enemies })); $spots = @($foes | ForEach-Object { $_.spot } | Sort-Object -Unique)
    Say ($foes.Count -eq 4 -and $spots.Count -eq 4) "in the fight at the first turn: $($foes.Count) on $($spots.Count) places"
    foreach ($e in @(& $of "balance_enemy")) { Write-Host "      $($e.data.enemy), level $($e.data.level): health $($e.data.hp), attack $($e.data.attack), speed $($e.data.speed)" }
    $strong = @(@(& $of "balance_enemy") | Where-Object { $_.data.changed -or $_.data.hp -ne $_.data.hp_game }); Say (-not $strong.Count) "made stronger, though there are only two heroes: $($strong.Count)"
    $plates = @(& $of "armor_plates"); Say ($plates.Count -eq 1 -and $plates[0].data.enemy -eq "SM_Portier" -and $plates[0].data.plates -eq 2) "plates: $(@($plates | ForEach-Object { "$($_.data.enemy) $($_.data.plates)" }) -join ', ')"
    $acted = @{}
    foreach ($t in $turns) { if (-not $t.data.player) { $acted["$($t.data.actor)"]++ } }
    Say ($acted.Count -eq 4) "kinds of enemies that took a turn: $($acted.Count) of 4"
    foreach ($k in ($acted.Keys | Sort-Object)) { Write-Host "      $($k): $($acted[$k])" }
    Write-Host "      turns in all: $($turns.Count), of the heroes: $(@($turns | Where-Object { $_.data.player }).Count)"
    $bad = @(& $of "balance_error"); Say (-not $bad.Count) "errors: $($bad.Count)"
    foreach ($b in $bad) { Write-Host "      $($b.data | ConvertTo-Json -Compress)" }
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-four-enemies")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($fight in @(, "fight")) {
        $dir = Join-Path $batch $fight
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario (New-Scenario)
        $limit = 420
        Write-Host "One fight by itself, hands off. About 3 minutes, three beeps when it is over."
        & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
        $t0 = Get-Date
        $game = $null
        while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
        if (-not $game) { throw "the game did not start in 2 minutes. Is Steam asking you to confirm something?" }
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            if (((Get-Date) - $shot).TotalSeconds -ge 2) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        $res = Join-Path $dir "result.json"
        if (Test-Path $res) { $r = Get-Content $res -Raw | ConvertFrom-Json; Say ($r.status -ne "fail" -or $r.reason -eq "everything planned was played") "ended: $($r.reason)" }
        else {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
        }
        $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
        if (-not $log) { Write-Host "   BAD the game left no log"; continue }
        $ev = { param($p) @(Select-String -Path $log.FullName -Pattern $p | ForEach-Object { $_.Line } | Where-Object { $_.TrimEnd().EndsWith("}") } | ForEach-Object { $_ | ConvertFrom-Json }) }
        Show-Fight $ev
    }
} catch {
    Write-Host "BAD the test script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if (Test-Path $keep) { Copy-Item $keep $dll -Force }
    if (-not $hadPics -and (Test-Path $gamePics)) { Remove-Item $gamePics -Recurse }
    $back = (Get-FileHash $dll).Hash -eq $before
    if ($back -and (Test-Path $keep)) { Remove-Item $keep }
    # Here, so that a run stopped with Ctrl+C leaves its zip as well.
    try { Stop-Transcript | Out-Null } catch { }
    $zip = "$batch.zip"
    for ($i = 1; $i -le 10; $i++) {
        try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
        catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
    }
    Beep-End
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
