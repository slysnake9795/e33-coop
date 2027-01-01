# Shared by the test scripts that run by themselves. Starts the game with a scenario and waits until the mod is awake in it (about 10 s after its start).
# The game sometimes crashes in its own startup code, before it has even shown the main menu (one launch of six on build 183). Such a launch is kept as
# startup-crash-N in the test's folder, with the crash files, and the game is started again, three times at most.
# Returns the moment of the launch that counts, or $null if the game never came up. "Crashed" ones are counted in $script:startupCrashes.
$script:startupCrashes = 0
function Start-Game([string]$steamExe, [string]$scenario, [string]$dir, [string]$win64, [string]$saves, [int]$pauseSec = 15) {
    $proc = "SandFall-Win64-Shipping"
    for ($n = 1; $n -le 3; $n++) {
        $t0 = Get-Date
        & $steamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir" | Out-Null
        while (-not (Get-Process $proc -ErrorAction SilentlyContinue) -and ((Get-Date) - $t0).TotalSeconds -lt 120) { Start-Sleep 1 }
        if (-not (Get-Process $proc -ErrorAction SilentlyContinue)) { Write-Host "   the game did not start in 2 minutes. Is Steam asking you to confirm something?"; return $null }
        $up = $false
        while (-not $up) {
            $there = [bool](Get-Process $proc -ErrorAction SilentlyContinue)   # before the look at the files: it may have written them and closed in between
            $log = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1
            $up = (Test-Path (Join-Path $dir "result.json")) -or ($log -and (Select-String -LiteralPath $log.FullName -Pattern '"ev":"mod_awake"' -Quiet)) -or ((Get-Date) - $t0).TotalSeconds -gt 120
            if (-not $there) { break }
            if (-not $up) { Start-Sleep 1 }
        }
        if ($up) { return $t0 }
        $script:startupCrashes++
        Write-Host "   the game closed itself $([int]((Get-Date) - $t0).TotalSeconds) s after its start, before the main menu (launch $n of 3)"
        Start-Sleep ([Math]::Min(5, $pauseSec))   # a crash report may still be written
        $to = Join-Path $dir "startup-crash-$n"
        New-Item -ItemType Directory -Force $to | Out-Null
        Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Move-Item -Destination $to
        $own = Join-Path (Split-Path $saves) "Crashes"
        $new = @(if (Test-Path $own) { Get-ChildItem $own -Directory }) + @(Get-ChildItem (Join-Path $win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue) + @(Get-Item (Join-Path $win64 "ue4ss\UE4SS.log") -ErrorAction SilentlyContinue)
        foreach ($c in $new) { if ($c -and $c.LastWriteTime -gt $t0) { Copy-Item $c.FullName $to -Recurse -Force -ErrorAction SilentlyContinue } }
        if ($n -lt 3) { Start-Sleep $pauseSec }   # lets Steam notice that the last one is closed
    }
    return $null
}
