# The last look at a build before it goes on both PCs. One launch, one fight by itself, at most 8 turns: one for each hero and enemy: everything that was tested apart runs together here, with the files an install brings.
# Unlike the other tests it puts in UE4SS.dll and dwmapi.dll too, not only main.dll: the fix for the crash in the first seconds is in UE4SS.dll (docs/DECISIONS.md D75).
# Gustave and Lune against GO_Cruler*1Luster*1, which two Demineurs must join: the Cruler has 2 plates, the Luster 1 Ward, Gustave armor from pictos. Lune has an Ice Stain from the start and casts Immolation, which spends it and must give 1 AP back. Nobody can die.
# Three beeps at the end, whatever happens. Puts the installed files back at the end, also after an error or Ctrl+C. Works on the copy REPEAT.sav, never saves.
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
. (Join-Path $PSScriptRoot "start-game.ps1")
$proc = "SandFall-Win64-Shipping"
$files = @("ue4ss\Mods\E33Coop\dlls\main.dll", "ue4ss\UE4SS.dll", "dwmapi.dll")
$end = ".before-last-test"
function Get-Hashes { @($files | ForEach-Object { (Get-FileHash (Join-Path $Win64 $_)).Hash }) -join " " }
$pics = "ue4ss\Mods\E33Coop\plates"
$gamePics = Join-Path $Win64 $pics
$hadPics = Test-Path $gamePics
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }
foreach ($f in @($files | ForEach-Object { (Join-Path $Win64 $_), (Join-Path $Build $_) }) + @((Join-Path $Build "$pics\up.png"), (Join-Path $Saves "e33coop-test\REPEAT.sav"))) { if (-not (Test-Path $f)) { Write-Host "STOP: not found: $f"; exit 1 } }
function Restore-Files { foreach ($f in $files) { $p = Join-Path $Win64 $f; if (Test-Path "$p$end") { Copy-Item "$p$end" $p -Force } } }
function Remove-Kept { foreach ($f in $files) { $p = (Join-Path $Win64 $f) + $end; if (Test-Path $p) { Remove-Item $p } } }
# Left by a run that was cut off (power, closed window): those are the really installed files.
Restore-Files; Remove-Kept
$before = Get-Hashes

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
    $cast = { param($skill) @{ hero = "Lune"; type = "skill"; skill = $skill; combo = @("perfect", "success"); "else" = @{ type = "attack"; combo = @("perfect", "success") } } }
    [ordered]@{
        name = "last"; save = "e33coop-test/REPEAT"; party = @("Frey", "Lune"); encounter = "GO_Cruler*1Luster*1"; enemy_level = 8
        expect = @{ battle_end = "any" }; close_pause = $true; action_delay_s = 0.5; combo_auto_success = 0; timeout_s = 200; hero_ap = 9
        immortal_heroes = $true; hero_hp = 99999; enemy_hp_x = 3; break_after = 99; defense_turns = @(, @("fail"))
        actions = @(@{ hero = "Frey"; type = "attack"; combo = @("perfect", "success") }, (& $cast "Immolation")); lune_stains = @(, @(, 3))
        builds = @{
            Frey = @{ level = 8; weapon = 5; attributes = "mixed"; pictos = @("ReviveWithPower", "FreeAimBurnShot", "SimpleBreaker"); picto_level = 3 }
            Lune = @{ level = 8; weapon = 5; attributes = "mixed"; pictos = @(); picto_level = 1 }
        }
        done = @{ Frey = 1; Lune = 1 }; max_turns = 8; launch_args = @("-e33solo=1", "-e33updates=off", "-e33platesui=1", "-e33platescard=3")
    }
}
function Show-Fight($ev) {
    $all = @(& $ev '"ev":"(tr_[a-z_]+|balance_[a-z]+|armor_[a-z_]+|ward_[a-z]+|hs_stain[a-z_]*|[a-z_]*_error|[a-z_]*_fault)"')
    $of = { param($n) @($all | Where-Object { $_.ev -eq $n }) }
    foreach ($f in @(& $of "tr_action_fallback")) { Write-Host "      COULD NOT do $($f.data.secondary): $($f.data.why)" }
    $turns = @(& $of "tr_turn"); $foes = @($(if ($turns.Count) { $turns[0].data.state.enemies }))
    Say ($foes.Count -eq 4) "enemies in the fight: $($foes.Count) of 4 ($($turns.Count) turns in all)"
    $plates = @(& $of "armor_plates"); Say ($plates.Count -eq 1 -and $plates[0].data.enemy -eq "GO_Cruler" -and $plates[0].data.plates -eq 2) "plates: $(@($plates | ForEach-Object { "$($_.data.enemy) $($_.data.plates)" }) -join ', ')"
    $wards = @(& $of "ward_unit"); Say ($wards.Count -eq 1 -and $wards[0].data.enemy -eq "GO_Luster" -and $wards[0].data.wards -eq 1) "Wards: $(@($wards | ForEach-Object { "$($_.data.enemy) $($_.data.wards)" }) -join ', ')"
    $armor = @(& $of "armor_hero" | Where-Object { $_.data.hero -eq "Frey" }); Say ($armor.Count -and $armor[-1].data.armor -gt 0) "Gustave's armor: $(if ($armor.Count) { $armor[-1].data.armor } else { 'none' })"
    $hits = @(& $of "armor_hit" | Where-Object { -not $_.data.enemy -and $_.data.landed }); Say ($hits.Count) "hits on heroes that went through the new armor and Magic Defense: $($hits.Count)"
    $ap = @(& $of "hs_stain_ap"); Say ($ap.Count -eq 1) "Lune got 1 AP back for a Stain: $($ap.Count) time(s)"
    $bad = @($all | Where-Object { $_.ev -match "_(error|fault)$" -and $_.ev -ne "hook_error" }); Say (-not $bad.Count) "errors: $($bad.Count)"   # hook_error: functions that an enemy's class doesn't have, in every fight
    foreach ($b in $bad | Select-Object -First 10) { Write-Host "      $($b.ev) $($b.data | ConvertTo-Json -Compress)" }
}

$batch = Join-Path $Work ((Get-Date -Format "yyyyMMdd-HHmmss") + "-last")
New-Item -ItemType Directory -Force $batch | Out-Null
try { Start-Transcript (Join-Path $batch "output.txt") -Force | Out-Null } catch { }
$back = $false
try {
    foreach ($f in $files) { Copy-Item (Join-Path $Win64 $f) ((Join-Path $Win64 $f) + $end) }
    foreach ($f in $files) { Copy-Item (Join-Path $Build $f) (Join-Path $Win64 $f) -Force }
    New-Item -ItemType Directory -Force $gamePics | Out-Null
    Copy-Item (Join-Path $Build "$pics\*") $gamePics -Force
    foreach ($fight in @(, "fight")) {
        $dir = Join-Path $batch $fight
        New-Item -ItemType Directory -Force $dir | Out-Null
        $scenario = Join-Path $dir "scenario.json"
        Save-Json $scenario (New-Scenario)
        $limit = 240
        Write-Host "One short fight by itself, hands off. At most 8 turns, then three beeps."
        $t0 = Start-Game $SteamExe $scenario $dir $Win64 $Saves
        if (-not $t0) { Write-Host "   BAD the game never came up in this fight"; continue }
        Say (-not $script:startupCrashes) "crashes in the first seconds: $($script:startupCrashes)"
        $shot = Get-Date
        while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $limit) {
            Start-Sleep 1
            # After a crash the game stays open behind its error window: nothing more comes, so don't wait out the limit.
            if (@(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 }).Count) { Write-Host "   the game crashed, closing it."; Start-Sleep 5; Stop-Process -Name $proc -Force -ErrorAction SilentlyContinue; Start-Sleep 3; break }
            if (((Get-Date) - $shot).TotalSeconds -ge 2) { Save-Picture $dir; $shot = Get-Date }
        }
        if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "   still open after $limit s, closing it."; Stop-Process -Name $proc -Force }
        Start-Sleep $SettleSec
        $res = Join-Path $dir "result.json"
        if (Test-Path $res) { $r = Get-Content $res -Raw | ConvertFrom-Json; Say ($r.status -ne "fail" -or $r.reason -match "^(everything planned was played|max_turns exceeded)$") "ended: $($r.reason)" }
        else {
            $dmp = @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })
            $dmp | ForEach-Object { Copy-Item $_.FullName $dir }
            Write-Host "   BAD no result (crash, freeze, closed by hand or too long). Crash files copied: $($dmp.Count)"
        }
        $loader = Join-Path $Win64 "ue4ss\UE4SS.log"; if (Test-Path $loader) { Copy-Item $loader $dir }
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
    Restore-Files
    if (-not $hadPics -and (Test-Path $gamePics)) { Remove-Item $gamePics -Recurse }
    $back = (Get-Hashes) -eq $before
    if ($back) { Remove-Kept }
    # Here, so that a run stopped with Ctrl+C leaves its zip as well.
    try { Stop-Transcript | Out-Null } catch { }
    $zip = "$batch.zip"
    for ($i = 1; $i -le 10; $i++) {
        try { Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force; break }
        catch { if ($i -eq 10) { Write-Host "BAD no zip ($($_.Exception.Message)). Send me the files in $batch instead." } else { Start-Sleep 2 } }
    }
    1..3 | ForEach-Object { try { [console]::Beep(1000, 500) } catch { }; Start-Sleep -Milliseconds 200 }
}
Write-Host "Done, send me this file: $zip"
Write-Host "Your normal build is back in the game: $back"
Write-Host $back
