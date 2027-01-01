# Every cutscene of the game for two players, on one PC, hands off, overnight:
#   powershell -ExecutionPolicy Bypass -File every-scene-test.ps1 -Build "...\build-NN" -Tools "...\tools" [-Quick] [-Hours 9]
# The game hosts, a stand-in (fakepeer.exe) is the other player. Each cutscene is started by its own game action, in its area (every-scene.json), not where the story
# would start it. One that crashes or gets stuck is noted, the game is started again, and the next one follows. Parts:
#   first   three of them, from early and late in the game. If none of the three comes through, it stops there
#   skip    every cutscene, skipped by both after 8 s
#   film    the finished films: the stand-in pauses them, and both skip out of that pause (a joining PC crashed there on 2026-12-31; here the game hosts). Build 201 or later
#   story   the steps of the story that play cutscenes: they lead into other cutscenes, talks, fights and areas
#   chain   those that led from one cutscene to the next, with the stand-in in the next one first (the black picture of 2026-12-31, D60)
#   camp    only when asked for: from the camp of Act 3, with Maelle and Verso, to Spring Meadows. Both crashes of the night of 2026-12-31 came there. Twice with a second player, once without
#   whole   every cutscene that worked, watched to its end, for as long as there is time
# Whatever goes wrong is done again in a fresh game, and then without a second player. Only what works alone and not for two is the mod's fault: the rest needs its
# place in the story. Results are written after each cutscene. The saves and the installed build are put back at the end, also after an error or Ctrl+C, and at the next
# sign-in to Windows if the PC went off.
param(
    [Parameter(Mandatory = $true)][string]$Build,
    [Parameter(Mandatory = $true)][string]$Tools,   # folder with fakepeer.exe
    [switch]$Quick,                                 # three cutscenes from early and late in the game: does it work at all?
    [double]$Hours = 9,
    [string]$Parts = "first,skip,film,story,chain,whole",
    [string]$Win64 = "",
    [string]$Work = "$env:PUBLIC\e33test",
    [string]$Saves = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames",
    [string]$SteamExe = "",
    [string]$List = "",
    [double]$Pace = 1                               # for the dry run on GitHub: all waits times this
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
if (-not $List) { $List = Join-Path $PSScriptRoot "every-scene.json" }
$rel = "ue4ss\Mods\E33Coop\dlls\main.dll"
$dll = Join-Path $Win64 $rel
$new = Join-Path $Build $rel
$keep = "$dll.before-four-heroes"   # same name as in the other test scripts: each of them puts back what another one left
$FakePeer = Get-ChildItem $Tools -Recurse -Filter "fakepeer.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 | ForEach-Object { $_.FullName }
if (-not $FakePeer) { Stop-Here "fakepeer.exe not found in $Tools" }
$start = Join-Path $Saves "e33coop-test\REPEAT.sav"   # Gustave and Lune in Spring Meadows: the stand-in has Lune, so that her body is there to be seen
foreach ($f in $dll, $new, $Saves, $start, $List) { if (-not (Test-Path $f)) { Stop-Here "not found: $f" } }
if (Test-Path $keep) { Copy-Item $keep $dll -Force; Remove-Item $keep }
$before = (Get-FileHash $dll).Hash
Add-Type -Namespace E33 -Name Awake -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);'
function Get-Files($root) {
    $h = @{}
    Get-ChildItem $root -Recurse -File | ForEach-Object { $h[$_.FullName.Substring($root.Length).TrimStart('\', '/')] = (Get-FileHash $_.FullName).Hash }
    $h
}
function Note($text) { Write-Host "   $text"; Add-Content (Join-Path $batch "results.txt") $text }
function Bad($text) { $script:good = $false; Note "BAD $text" }
function Save-Json($path, $obj) { [IO.File]::WriteAllText($path, ($obj | ConvertTo-Json -Depth 12)) }   # no BOM
function Nap($s) { Start-Sleep -Milliseconds ([int]($s * 1000 * $Pace)) }
# A small picture, and how bright it is on average (0 to 255, -1: no picture).
function Save-Picture($name) {
    $png = Join-Path $batch "tmp.png"
    try {
        & (Join-Path $PSScriptRoot "screenshot.ps1") -Out $png 2>$null | Out-Null
        $img = [System.Drawing.Image]::FromFile($png)
        $small = New-Object System.Drawing.Bitmap 640, 360; $g = [System.Drawing.Graphics]::FromImage($small); $g.DrawImage($img, 0, 0, 640, 360); $g.Dispose(); $img.Dispose()
        $small.Save((Join-Path $pictures "$name.jpg"), [System.Drawing.Imaging.ImageFormat]::Jpeg)
        $sum = 0; for ($x = 8; $x -lt 640; $x += 16) { for ($y = 8; $y -lt 360; $y += 16) { $c = $small.GetPixel($x, $y); $sum += [math]::Max($c.R, [math]::Max($c.G, $c.B)) } }
        $small.Dispose(); Remove-Item $png
        return $sum / (40 * 22)
    } catch { return -1 }   # the game is closing or loading
}
function Stop-All {
    if ($script:peer -and -not $script:peer.HasExited) { Stop-Process -Id $script:peer.Id -Force -ErrorAction SilentlyContinue }
    $script:peer = $null
    if (Get-Process $proc -ErrorAction SilentlyContinue) { Stop-Process -Name $proc -Force -ErrorAction SilentlyContinue; Nap 6 }   # let Steam notice
}
# The new lines of a file that the game is still writing.
function Read-New($tail) {
    try { $fs = New-Object IO.FileStream $tail.path, ([IO.FileMode]::Open), ([IO.FileAccess]::Read), ([IO.FileShare]"ReadWrite,Delete") } catch { return }
    try {
        [void]$fs.Seek($tail.at, [IO.SeekOrigin]::Begin)
        $buf = New-Object byte[] 262144
        while (($n = $fs.Read($buf, 0, $buf.Length)) -gt 0) {
            $tail.at += $n
            $parts = ($tail.rest + [Text.Encoding]::UTF8.GetString($buf, 0, $n)).Split("`n")
            $tail.rest = $parts[-1]
            for ($i = 0; $i -lt $parts.Count - 1; $i++) { $parts[$i] }
        }
    } finally { $fs.Dispose() }
}
# A case that came through: was it good? Waits count too: the run of build 198 came through with three waits of 45 s, one on a black picture.
function Get-End($x) {
    if (-not $x.scenes.Count) { return "nothing", $(if ($x.asked) { "asked for, but no picture came" } else { "no cutscene came" }) }
    if ($x.in_vain) { return "wait", "waited $($x.waits) s in vain for the other player in a cutscene" }
    if ($x.waits -gt 10) { return "wait", "waited $($x.waits) s for the other player in a cutscene" }
    if ($x.still -gt 10) { return "wait", "the game stood still for $($x.still) s without a cutscene" }
    if ($x.light -ge 0 -and $x.light -lt 5) { return "black", "the picture is black afterwards" }
    "ok", ""
}
$events = 'tr_step|tr_step_done|tr_soft_timeout|tr_game_action|tr_scene_on|tr_scene_off|tr_scenes|tr_result|coop_barrier_release|coop_cinematic_trigger|coop_scene_wait|tr_hero_bodies|game_message_box'
$crashes = 0
$films = "Act01/TheGommage/MCS_TheGommageP2_PreRender", "Act01/TheDeparture/MCS_TheDeparture_V2_Prerender", "Act03/EndingIfMaelleWins/MCS_EndingIfMaelleWins_P2_PreRender", "Act03/EndingIfVersoWins/MCS_EndingIfVersoWins_P2_PreRender"
$filmCases = "TheGommage_P2", "TheDeparture", "story-TheDeparture", "EndingIfMaelleWins_P2", "EndingIfVersoWins_P2"
# One launch of the game for these cases, one after the other. Each gets its result; $went is how many have one, since a crash or a stuck one ends the launch.
function Start-Launch($cases, $mode, $list) {
    $script:launches++
    $alone = $mode -like "*alone"; $skips = $mode -notlike "whole*"
    $dir = Join-Path $batch ("{0:000}-{1}" -f $script:launches, $mode)
    New-Item -ItemType Directory -Force $dir | Out-Null
    Copy-Item $start (Join-Path $Saves "e33coop-test\everyscene.sav") -Force
    $steps = New-Object Collections.ArrayList; $of = @{}; $level = ""
    if (-not $alone) { [void]$steps.Add(@{ do = "wait_join"; players = 1; timeout = 200 }); [void]$steps.Add(@{ do = "wait"; s = 5 }) }
    for ($i = 0; $i -lt $cases.Count; $i++) {
        $c = $cases[$i]
        if ($c.level -ne $level) { foreach ($s in @{ do = "change_map"; level = $c.level }, @{ do = "wait"; s = 2 }, @{ do = "wait_world"; s = 5; timeout = 600 }) { $of[$steps.Count] = $i; [void]$steps.Add($s) }; $level = $c.level }
        $of[$steps.Count] = $i; [void]$steps.Add(@{ do = "game_action"; path = $c.path; timeout = 60 })
        $play = @{ do = "scenes"; least = 0; calm_s = 15; timeout = 3600; soft = $true }; if ($skips) { $play.skip_s = 8 }
        $of[$steps.Count] = $i; [void]$steps.Add($play)
    }
    [void]$steps.Add(@{ do = "end" })
    $role = @("-e33role=host", "-e33port=7777", "-e33owners=Lune:1", "-e33updates=off")   # also alone: without a role the mod doesn't look at cutscenes. Nobody is there to wait for
    $sc = [ordered]@{ name = "everyscene_$mode"; timeout_s = 86400; close_pause = $true; save = "e33coop-test/everyscene"; launch_args = $role; explore = @($steps); expect = @{} }
    if (-not $alone) { $sc.wait_players = 1 }
    $scenario = Join-Path $dir "scenario.json"; Save-Json $scenario $sc
    $along = [ordered]@{ list = @($list | Where-Object { $null -ne $_ }); ahead = [bool]$list }; if ($skips) { $along.skip_s = 6 }
    if ($mode -like "film*") { $along.skip_s = 5; $along.stop = @{}; foreach ($f in $films) { $along.stop["/Game/Cinematics/Lumiere/$f.$(($f -split '/')[-1])"] = 2.9 } }
    $standIn = Join-Path $dir "stand-in.json"
    Save-Json $standIn ([ordered]@{ player_name = "FakeClient"; game_build = 23765773; mod_version = "current"; gameplay_mods = @(); join = $true; session = $true; actions = @(@{ type = "attack" })
        own_hero = @{ hero = "Lune"; behind_s = 0.6; circle = 250 }; talk_along = @{ line_s = 0.3; question_s = 1 }; scene_along = $along })
    $peerArgs = @("client", "--connect", "127.0.0.1:7777", "--script", "`"$standIn`"", "--timeout", "86400", "--log", "`"$(Join-Path $dir 'stand-in.jsonl')`"")
    Nap 8   # lets Steam notice that the last one is closed
    $t0 = Get-Date
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720 "-e33test=$scenario" "-e33run=$dir"
    while (-not (Get-Process $proc -ErrorAction SilentlyContinue)) { if (((Get-Date) - $t0).TotalSeconds -gt 120) { break }; Start-Sleep -Milliseconds 500 }
    $tail = $null; $joined = $alone; $now = 0.0; $wall = Get-Date
    $at = -1; $x = $null; $next = 0; $why = ""; $box = $null
    $done = {   # the case that is on has its result
        param($what, $text)
        $r = [ordered]@{ name = $cases[$at].name; mode = $mode; result = $what; text = $text; scenes = @($x.scenes); seconds = [math]::Round($now - $x.since); start_wait_s = $x.waits; stood_still_s = $x.still; after_wait_s = $x.held; bodies = $x.bodies; fight = $x.fight; launch = $script:launches }
        $script:results[$r.name] += @{ $mode = $r }
        Add-Content (Join-Path $batch "cases.jsonl") ($r | ConvertTo-Json -Compress -Depth 4)
        $script:count++
        Write-Host ("   {0} {1} {2}: {3}{4}" -f (Get-Date -Format "HH:mm"), "$($script:count)/$($script:total)", $r.name, $what, $(if ($text) { " ($text)" }))
    }
    while ($true) {
        Start-Sleep -Milliseconds ([int][math]::Max(50, 1000 * $Pace))
        [IO.File]::WriteAllText((Join-Path $safe "alive.txt"), "x")
        if (-not $tail) { $f = Get-ChildItem $dir -Filter "e33coop-*.jsonl" | Select-Object -First 1; if ($f) { $tail = @{ path = $f.FullName; at = 0L; rest = "" }; $wall = Get-Date } }
        $running = [bool](Get-Process $proc -ErrorAction SilentlyContinue)
        $ended = $false; $lines = @(if ($tail) { Read-New $tail })
        if ($lines.Count) { $wall = Get-Date }
        foreach ($line in $lines) {
            if ($line -match '"ts":([\d.]+)') { $now = [double]$Matches[1] }
            if ($x -and -not $x.fight -and $line -match '"turn":[1-9]') { $x.fight = $true }
            if ($line -notmatch "`"ev`":`"($events)`"") { continue }
            try { $e = $line | ConvertFrom-Json } catch { continue }
            $d = $e.data
            switch ($e.ev) {
                "tr_step" {
                    if (-not $joined) { $script:peer = Start-Process $FakePeer -ArgumentList $peerArgs -PassThru -WindowStyle Hidden; $joined = $true }
                    $n = [int]$d.step
                    if ($of.ContainsKey($n) -and $of[$n] -ne $at) { $at = $of[$n]; $x = @{ phase = "area"; since = $now; scenes = @(); on = $false; off = $now; on_at = 0.0; run = 0; still = 0; waitRun = 0; waits = 0.0; in_vain = $false; bodies = $null; held = 0.0; fight = $false; asked = ""; pics = 0; pic = 0.0; title = 0; light = -1 } }
                    if ($x -and $d.do -in "game_action", "scenes") { if ($x.phase -eq "area") { $x.since = $now }; $x.phase = "$($d.do)"; $x.off = $now }
                }
                "tr_game_action" { if ($d.how -ne "ran") { $why = "the game doesn't start it: $($d.how)" } }
                "coop_cinematic_trigger" { if ($x) { $x.asked = "$($d.sequence)" } }
                "tr_scene_on" { if ($x) { $x.on = $true; $x.on_at = $now; $x.scenes += "$($d.scene)"; $x.pic = $now + $(if ($skips) { 4 } else { 15 }) } }
                "tr_scene_off" { if ($x) { $x.on = $false; $x.off = $now; $x.pic = $now + 8 } }
                "coop_barrier_release" { if ($x) { $x.held = [math]::Max($x.held, [math]::Round([double]$d.waited_s, 1)) } }
                "tr_hero_bodies" { if ($x) { $x.bodies = $d } }
                "coop_scene_wait" { if ($x -and -not $d.on) { $x.waits = [math]::Max($x.waits, [math]::Round([double]$d.waited_s, 1)); if ($d.timeout) { $x.in_vain = $true } } }
                "tr_scenes" {
                    if (-not $x) { continue }
                    if ($d.stands_still -and -not $d.on) { $x.run++; $x.still = [math]::Max($x.still, $x.run) } else { $x.run = 0 }
                    if ($d.waits) { $x.waitRun++; $x.waits = [math]::Max($x.waits, $x.waitRun) } else { $x.waitRun = 0 }   # also in the middle of it
                    if ($d.level -eq "Level_MainMenu" -and -not $d.on) { $x.title++ } else { $x.title = 0 }
                }
                "tr_step_done" {
                    if (-not $x -or $d.do -ne "scenes") { continue }
                    $next = $at + 1
                    if ($x.on) { & $done "stuck" "the cutscene never ended" } else { $v = Get-End $x; & $done $v[0] $v[1] }
                    $x = $null
                }
                "game_message_box" { if (-not $box) { $box = Get-Date } }   # "Fatal error": the game has crashed, but its process stays. In the night of 2026-12-31 that read as "froze" and "didn't load"
                "tr_result" { $ended = $true; if (-not $why) { $why = "$($d.reason)" } }
            }
        }
        if ($ended -or -not $running) {
            if (-not $running -and -not $ended -and ((Get-Date) - $t0).TotalSeconds -lt 20 * $Pace) { continue }
            if ($x) {
                $next = $at + 1
                if ($ended) { & $done "failed" $why } else { & $done "crash" "the game closed itself $(if ($x.phase -eq 'area') { 'on the way into the area' } elseif ($x.on) { 'in the cutscene' } else { 'outside of the cutscene' })" }
                $x = $null
            }
            break
        }
        if ($x -and $tail -and $now -ge $x.pic -and $x.pic -gt 0) {
            $x.pics++; $light = Save-Picture ("{0:000}-{1}-{2}-{3}" -f $script:launches, $cases[$at].name, $x.pics, $(if ($x.on) { "in" } else { "after" }))
            $x.light = if ($x.on) { -1 } else { $light }
            $x.pic = if ($x.on -and -not $skips) { $now + 45 } else { 0 }
        }
        $silent = ((Get-Date) - $wall).TotalSeconds
        $stuck = ""; $what = "stuck"
        if (-not $x) { if ($silent -gt 240 * $Pace -or (-not $tail -and ((Get-Date) - $t0).TotalSeconds -gt 300 * $Pace)) { break } }   # never got to the first one
        elseif ($box) { if (((Get-Date) - $box).TotalSeconds -gt 15 * $Pace) { $what = "crash"; $stuck = "the game crashed $(if ($x.phase -eq 'area') { 'on the way into the area' } elseif ($x.on) { 'in the cutscene' } else { 'outside of the cutscene' })" } }   # 15 s: it is still writing its crash file
        elseif ($x.phase -eq "area") { if ($silent -gt 180 * $Pace -or $now - $x.since -gt 180) { $what = "area"; $stuck = "the area $($cases[$at].level) didn't load" } }
        elseif ($silent -gt 90 * $Pace) { $stuck = "the game froze $(if ($x.on) { 'in the cutscene' } else { 'outside of a cutscene' })" }
        elseif ($x.fight -and -not $x.on) { $v = Get-End $x; $what = $v[0]; $stuck = "$($v[1]) leads into a fight".Trim() }
        elseif ($x.title -ge 10) { $v = Get-End $x; $what = $v[0]; $stuck = "$($v[1]) leads to the title screen".Trim() }
        elseif ($x.on) { if ($now - $x.on_at -gt $(if ($skips) { 150 } else { 1500 })) { $stuck = "the cutscene never ended" } }
        elseif ($x.run -gt 60) { $stuck = "the game stood still for $($x.run) s without a cutscene" }
        elseif ($now - $x.off -gt 120) { $stuck = "the hero never came back" }
        if ($stuck) { [void](Save-Picture ("{0:000}-{1}-{2}" -f $script:launches, $cases[$at].name, $what)); $next = $at + 1; & $done $what $stuck; $x = $null; break }
        if ((Get-Date) -gt $until) { $script:over = $true; break }
    }
    Stop-All
    foreach ($c in @(Get-ChildItem (Join-Path $Win64 "ue4ss") -Filter "crash_*.dmp" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -gt $t0 })) {
        if ($script:crashes -lt 3) { Copy-Item $c.FullName $dir }; $script:crashes++   # a few are enough
    }
    if ($next -eq 0) { $script:empty++; Note "launch $($script:launches) got to no cutscene ($why)" } else { $script:empty = 0 }
    $script:went = $next
}
# All cases, with as many launches as it takes. An area that fails twice in a row isn't tried any more.
function Start-Part($cases, $mode, $list, [switch]$Fresh) {
    $left = @($cases); $script:empty = 0; $fails = @{}; $script:count = 0; $script:total = $left.Count
    while ($left.Count -and -not $script:over) {
        if ((Get-Date) -gt $until) { $script:over = $true; break }
        $now = @(if ($Fresh) { $left[0] } else { $left })
        Start-Launch $now $mode $list
        $n = $script:went
        if ($n -gt 0) {
            $last = $now[$n - 1]; $r = $script:results[$last.name][$mode]
            if ($r.result -eq "area" -or $r.text -like "*way into the area") { $fails[$last.level]++ }
        }
        $left = @($left | Select-Object -Skip $n | Where-Object { $fails[$_.level] -lt 2 -or -not $fails[$_.level] })
        if ($script:empty -ge 3) { Bad "the game didn't get to a cutscene three times in a row, this part is left out ($mode)"; return }
    }
}
function Get-Result($c, $mode) { if ($script:results[$c.name]) { $script:results[$c.name][$mode] } }
function Test-Wrong($c, $mode) { $r = Get-Result $c $mode; $r -and $r.result -ne "ok" -and -not ($c.kind -eq "story" -and $r.result -eq "nothing") }
# What went wrong: once more in a fresh game, and then without the other player.
function Start-Triage($cases, $mode, $list) {
    $wrong = @($cases | Where-Object { Test-Wrong $_ $mode })
    if (-not $wrong.Count) { return }
    Write-Host "Once more, each in a fresh game ($($wrong.Count)):"
    Start-Part $wrong "$mode-again" $list -Fresh
    $still = @($wrong | Where-Object { Test-Wrong $_ "$mode-again" })
    if (-not $still.Count) { return }
    Write-Host "Without a second player, to see whose fault it is ($($still.Count)):"
    Start-Part $still "$mode-alone" @() -Fresh
}
function Write-Verdict($cases, $mode, $title) {
    $ran = @($cases | Where-Object { Get-Result $_ $mode })
    if (-not $ran.Count) { return }
    $fine = 0; $quiet = @(); $place = @(); $open = @(); $second = @(); $bads = @()
    foreach ($c in $ran) {
        $r = Get-Result $c $mode
        if (-not (Test-Wrong $c $mode)) { if ($r.result -eq "ok") { $fine++ } else { $quiet += $c.name }; continue }
        $again = Get-Result $c "$mode-again"; $alone = Get-Result $c "$mode-alone"
        if ($again -and $again.result -eq "ok") { $fine++; $second += "$($c.name): $($r.result), $($r.text)" }
        elseif (-not $again -or -not $alone) { $open += "$($c.name): $($r.result), $($r.text)" }
        elseif ($alone.result -eq "ok") { $bads += "$($c.name): $($again.result), $($again.text)" }
        else { $place += "$($c.name): $($alone.result), $($alone.text)" }
    }
    Note ""
    Note "${title}: $fine of $($cases.Count) went through with two players"
    if ($ran.Count -lt $cases.Count) { Note "  not tried: $(@($cases | Where-Object { -not (Get-Result $_ $mode) } | ForEach-Object { $_.name }) -join ', ')" }
    foreach ($b in $bads) { Bad "works alone and not with two: $b" }
    foreach ($b in $second) { Bad "only on the second try: $b" }
    foreach ($b in $open) { Bad "no time left to find out why: $b" }
    foreach ($b in $place) { Note "  doesn't work alone either, needs its place in the story: $b" }
    if ($quiet.Count) { Note "  no cutscene came from these story steps: $($quiet -join ', ')" }
    # Does the game give the heroes new bodies after a cutscene (D61)? A change of area always does.
    $seen = @($ran | ForEach-Object { Get-Result $_ $mode } | Where-Object { $_.scenes.Count -and $_.bodies -and $_.bodies.area_same })
    $fresh = @($seen | Where-Object { $_.bodies.new -or $_.bodies.gone })
    Note "  heroes with a new body or none after a cutscene without a change of area: $($fresh.Count) of $($seen.Count)"
    foreach ($r in $fresh) { Note "    $($r.name): new $($r.bodies.new); gone $($r.bodies.gone)" }
}
$Saves = (Get-Item $Saves).FullName.TrimEnd('\', '/')
$name = (Get-Date -Format "yyyyMMdd-HHmmss") + "-everyscene"
$batch = Join-Path $Work $name; $pictures = Join-Path $batch "pictures"
$safe = Join-Path $Work "$name-saves"   # not in the zip
New-Item -ItemType Directory -Force $batch, $pictures, $safe | Out-Null
$was = $null; $peer = $null; $back = $false; $savesOk = $false; $good = $false
$results = @{}; $launches = 0; $went = 0; $empty = 0; $over = $false; $count = 0; $total = 0
$until = (Get-Date).AddHours($Hours)
$later = "HKCU:\Software\Microsoft\Windows\CurrentVersion\RunOnce"; $laterName = "E33TestPutBack"
# For a PC that goes off in the middle: runs once at the next sign-in. Saves that were written after the test's last sign of life are the player's own and stay.
$putBack = @'
$seen = (Get-Item "{0}\alive.txt").LastWriteTime.AddMinutes(3)
if ((Test-Path "{1}") -and (Get-FileHash "{2}").Hash -eq "{3}") {{ Copy-Item "{1}" "{2}" -Force; Remove-Item "{1}" }}
Get-ChildItem "{0}\saves" -Recurse -File | ForEach-Object {{
    $to = Join-Path "{4}" $_.FullName.Substring("{0}\saves\".Length)
    if (-not (Test-Path $to) -or ((Get-Item $to).LastWriteTime -lt $seen -and (Get-FileHash $to).Hash -ne (Get-FileHash $_.FullName).Hash)) {{ Copy-Item $_.FullName $to -Force }}
}}
Remove-Item "{4}\e33coop-test\everyscene.sav" -ErrorAction SilentlyContinue
'@
try {
    Copy-Item $Saves (Join-Path $safe "saves") -Recurse   # before the game starts
    $was = Get-Files (Join-Path $safe "saves")
    [IO.File]::WriteAllText((Join-Path $safe "alive.txt"), "x")
    [IO.File]::WriteAllText((Join-Path $safe "back.ps1"), ($putBack -f $safe, $keep, $dll, (Get-FileHash $new).Hash, $Saves), (New-Object Text.UTF8Encoding $true))
    if (-not (Test-Path $later)) { New-Item $later -Force | Out-Null }
    Set-ItemProperty $later $laterName "powershell -WindowStyle Hidden -ExecutionPolicy Bypass -File $safe\back.ps1"
    Copy-Item $dll $keep
    Copy-Item $new $dll -Force
    $good = $true
    [void][E33.Awake]::SetThreadExecutionState([uint32]"0x80000003")   # no sleep and no dark screen as long as this runs
    New-Item -ItemType Directory -Force (Join-Path $Saves "e33coop-test") | Out-Null
    $all = Get-Content $List -Raw | ConvertFrom-Json
    $scenes = @($all.scenes); $story = @($all.story)
    foreach ($c in $story) { if (@($scenes | Where-Object { $_.name -eq $c.name }).Count) { $c.name = "story-" + $c.name } }   # the same name in both lists
    $three = @($scenes | Where-Object { $_.name -in "MyFlower_P2", "EvequeIntro", "MeetingThePaintress" })
    if ($Quick) { $Parts = "first"
        Write-Host "Three cutscenes, about 5 minutes, hands off." }
    else { Write-Host "$($scenes.Count) cutscenes and $($story.Count) steps of the story, at most $Hours hours, hands off. Results so far are always in $batch\results.txt" }
    $do = $Parts.Split(",")
    if ($do -contains "first" -and $three.Count) {
        Write-Host "Three first, to see that it works at all:"; Start-Part $three "first"
        $came = @($three | Where-Object { $r = Get-Result $_ "first"; $r -and $r.scenes.Count })
        Note "The first three: $($came.Count) of $($three.Count) cutscenes started"
        if (-not $came.Count) { $do = @(); Bad "none of the first three cutscenes started, so the test stops here" }
    }
    if ($do -contains "camp") {
        $way = @(foreach ($n in "story-MeetingRealRenoir", "story-RedAndWhiteTree", "SMStart") { @($scenes + $story | Where-Object { $_.name -eq $n })[0] })
        foreach ($m in "camp-1", "camp-2", "camp-alone") {
            Write-Host "From the camp of Act 3 to Spring Meadows, $(if ($m -eq 'camp-alone') { 'without' } else { 'with' }) a second player:"; $script:count = 0; $script:total = $way.Count; Start-Launch $way $m
            $r = Get-Result $way[2] $m
            $s = if (-not $r) { "got no result there" } elseif ($r.result -eq "crash" -and $r.text -like "*way into the area") { "CRASH on the way to Spring Meadows" } elseif ($r.scenes.Count) { "came through" } else { "$($r.result), $($r.text)" }
            if ($s -eq "came through") { Note "$($m): $s" } else { Bad "$($m): $s" }
        }
    }
    if ($do -contains "skip" -and -not $over) { Write-Host "Every cutscene, skipped by both:"; Start-Part $scenes "skip"; Start-Triage $scenes "skip"; Write-Verdict $scenes "skip" "Cutscenes, skipped" }
    if ($do -contains "film" -and -not $over) {
        $movies = @($scenes + $story | Where-Object { $_.name -in $filmCases })
        if ($movies.Count) { Write-Host "Finished films, paused by the other player and skipped by both:"; Start-Part $movies "film"; Start-Triage $movies "film"; Write-Verdict $movies "film" "Films, paused and then skipped" }
    }
    if ($do -contains "story" -and -not $over) { Write-Host "The story's own steps:"; Start-Part $story "story"; Start-Triage $story "story"; Write-Verdict $story "story" "Steps of the story" }
    if ($do -contains "chain" -and -not $over) {
        $chained = @($scenes + $story | Where-Object { $c = $_; $r = Get-Result $c $(if ($c.kind -eq "story") { "story" } else { "skip" }); $r -and $r.result -eq "ok" -and @($r.scenes).Count -gt 1 })
        $order = @($chained | Sort-Object { -@((Get-Result $_ $(if ($_.kind -eq "story") { "story" } else { "skip" })).scenes).Count })   # the longest first: the stand-in takes the first one that fits
        $ahead = @(foreach ($c in $order) { @((Get-Result $c $(if ($c.kind -eq "story") { "story" } else { "skip" })).scenes); "" })
        if ($chained.Count) { Write-Host "One cutscene after the other, the other player is always in the next one first:"; Start-Part $chained "chain" $ahead; Start-Triage $chained "chain" $ahead; Write-Verdict $chained "chain" "Cutscenes that lead to the next one, she is there first" }
        else { Note ""; Note "No step led from one cutscene to another, so the order of 2026-12-31 wasn't tried" }
    }
    if ($do -contains "whole" -and -not $over) {
        $long = @($scenes | Where-Object { $r = Get-Result $_ "skip"; $a = Get-Result $_ "skip-again"; (($r -and $r.result -eq "ok") -or ($a -and $a.result -eq "ok")) -and $_.name -notlike "*CREDIT*" })
        Write-Host "Watched to the end, for as long as there is time:"; Start-Part $long "whole"; if (-not $over) { Start-Triage $long "whole" }; Write-Verdict $long "whole" "Cutscenes, watched to the end (without the credits)"
    }
    if ($Quick -and @($three | Where-Object { Test-Wrong $_ "first" }).Count) { $good = $false }
} catch {
    $good = $false
    Write-Host "BAD the script stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
    $_ | Out-String | Set-Content (Join-Path $batch "script-error.txt")
} finally {
    Stop-All
    Start-Sleep 2
    [void][E33.Awake]::SetThreadExecutionState([uint32]"0x80000000")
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
    if ($back -and $savesOk) { Remove-ItemProperty $later $laterName -ErrorAction SilentlyContinue }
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
