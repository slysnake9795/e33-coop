# Plays the same scripted fight twice, alone, with the same random seed, and zips both logs.
#   powershell -ExecutionPolicy Bypass -File repeat-fight.ps1 [-Encounter "SM_Lancelier*1"] [-Seed 1234] [-NewSave]
# Any difference in attacks or targets between the two runs is a choice that the shared seed does not control.
# Compare with: python3 tools/dev/compare-hits.py runA runB
# Works on a COPY of your newest save (SaveGames\e33coop-test\REPEAT.sav), loaded with autosave off.
# The save must be in a zone that has battle arenas (Spring Meadows for the default fight). Close the game first; Steam open.
param(
    [string]$Encounter = "SM_Lancelier*1",
    [int]$Seed = 1234,
    [int]$Runs = 2,
    [int]$TimeoutSec = 900,
    [switch]$NewSave,
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
# No spaces: these paths go through Steam's command line.
if ($Work -match '\s') { Write-Host "STOP: -Work must not contain spaces ($Work)."; exit 1 }

$copy = Join-Path $Saves "e33coop-test\REPEAT.sav"
if ($NewSave -or -not (Test-Path $copy)) {
    $src = Get-ChildItem $Saves -Recurse -File -Filter "EXPEDITION_*.sav" |
        Where-Object { $_.BaseName -match '^EXPEDITION_\d+$' -and $_.FullName -notmatch 'e33coop|saves-backup' } |
        Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $src) { Write-Host "STOP: no save found in $Saves"; exit 1 }
    New-Item -ItemType Directory -Force (Split-Path $copy) | Out-Null
    Copy-Item $src.FullName $copy -Force
    Write-Host "Using a copy of $($src.Name), saved $($src.LastWriteTime)"
} else { Write-Host "Using the save copied earlier (-NewSave to take a new one)" }

$batch = Join-Path $Work (Get-Date -Format "yyyyMMdd-HHmmss")
New-Item -ItemType Directory -Force $batch | Out-Null
$scenario = Join-Path $batch "scenario.json"
$sc = [ordered]@{
    name = "solo_repeat"; save = "e33coop-test/REPEAT"; encounter = $Encounter
    timeout_s = ($TimeoutSec - 120); action_delay_s = 1.5; combo_auto_success = 0; max_turns = 40
    launch_args = @("-e33role=host", "-e33transport=steam", "-e33seed=$Seed", "-e33updates=off")
    actions = @(@{ type = "attack"; target = 0 }); defense = @("fail", "parry")
    expect = @{ battle_end = "any" }
}
# No BOM: the mod's JSON reader gets the raw bytes.
[IO.File]::WriteAllText($scenario, ($sc | ConvertTo-Json -Depth 6))

for ($i = 1; $i -le $Runs; $i++) {
    $run = Join-Path $batch "run$i"
    New-Item -ItemType Directory -Force $run | Out-Null
    Write-Host "Run $i of ${Runs}: starting the game. Hands off until it closes by itself."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$run"
    $t0 = Get-Date
    $game = $null
    while (-not $game -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 2; $game = Get-Process $proc -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if (-not $game) { Write-Host "STOP: the game did not start in 2 minutes. Is Steam asking you to confirm something?"; exit 1 }
    while ((Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) { Start-Sleep 2 }
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "Run ${i}: still open after $TimeoutSec s, closing it."; Stop-Process -Name $proc -Force }
    $log = Get-ChildItem $run -Filter "e33coop-*.jsonl" | Select-Object -First 1
    $hits = if ($log) { @(Select-String -Path $log.FullName -Pattern '"coop_enemy_hit"' -SimpleMatch).Count } else { 0 }
    $res = Join-Path $run "result.json"
    $why = if (Test-Path $res) { (Get-Content $res -Raw | ConvertFrom-Json).reason } else { "no result written (crash, freeze or timeout)" }
    Write-Host "Run ${i}: $hits enemy hits logged. $why"
    Start-Sleep 8   # let Steam notice that the game has closed
}
$zip = "$batch.zip"
Compress-Archive -Path "$batch\*" -DestinationPath $zip -Force
Write-Host "Done: $zip"
