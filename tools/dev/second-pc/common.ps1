# Shared by pack.ps1, install.ps1 and get-logs.ps1.

# Gameplay mods that the co-op mod compares between the two PCs (same rule as read_gameplay_mods in native/sync/coop.cpp).
function Get-ModList([string]$win64) {
    $builtin = "CheatManagerEnablerMod", "ConsoleCommandsMod", "ConsoleEnablerMod", "SplitScreenMod", "LineTraceMod",
               "BPML_GenericFunctions", "BPModLoaderMod", "Keybinds", "E33Coop", "E33Explore"
    $list = @()
    $txt = Join-Path $win64 "ue4ss/Mods/mods.txt"
    if (Test-Path $txt) {
        foreach ($l in Get-Content $txt) {
            if ($l -match '^\s*;' -or $l -notmatch '^([^:]+?)\s*:.*1') { continue }
            if ($builtin -notcontains $Matches[1]) { $list += $Matches[1] }
        }
    }
    @($list | Sort-Object)
}

# .pak mods in the game folder: also part of that comparison.
function Get-PakMods([string]$win64) {
    $paks = Join-Path (Split-Path (Split-Path $win64)) "Content/Paks"
    @(foreach ($d in "~mods", "LogicMods") {
        $p = Join-Path $paks $d
        if (Test-Path -LiteralPath $p) { Get-ChildItem -LiteralPath $p -File | Where-Object { $_.Extension -eq ".pak" } | ForEach-Object { $_.Name } }
    }) | Sort-Object
}

# The game's version, as Steam stores it (what the mod compares), "" if not found.
function Get-GameBuild([string]$win64) {
    $common = Split-Path (Split-Path (Split-Path (Split-Path $win64)))
    $acf = Join-Path (Split-Path $common) "appmanifest_1903340.acf"
    if ((Test-Path $acf) -and (Get-Content $acf -Raw) -match '"buildid"\s+"(\d+)"') { return $Matches[1] }
    return ""
}

function Find-Game {
    $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { return "" }
    $libs = @($steam)
    $vdf = Join-Path $steam "steamapps/libraryfolders.vdf"
    if (Test-Path $vdf) { foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) { $libs += $m.Groups[1].Value.Replace("\\", "\") } }
    foreach ($l in $libs) {
        $p = Join-Path $l "steamapps/common/Expedition 33/Sandfall/Binaries/Win64"
        if (Test-Path (Join-Path $p "SandFall-Win64-Shipping.exe")) { return (Resolve-Path $p).Path }
    }
    return ""
}

function Test-UpdatesOff([string]$ini) { (Test-Path $ini) -and ([IO.File]::ReadAllText($ini) -match '(?m)^\s*updates\s*=\s*off\s*$') }

# Other options in the file are kept. The mod reads the file without a BOM.
function Set-UpdatesOff([string]$ini) {
    $text = $(if (Test-Path $ini) { [IO.File]::ReadAllText($ini) } else { "" })
    $text = [regex]::Replace($text, '(?m)^[ \t]*updates[ \t]*=[^\r\n]*(\r?\n|$)', "")
    if ($text -and -not $text.EndsWith("`n")) { $text += "`r`n" }
    [IO.File]::WriteAllText($ini, $text + "updates = off`r`n", (New-Object System.Text.UTF8Encoding $false))
}

# A copy of the player's saves in Documents, before the first co-op session.
function Backup-Saves {
    $src = "$env:LOCALAPPDATA\Sandfall\Saved\SaveGames"
    if (-not (Test-Path $src)) { Write-Host "No saves on this PC yet, nothing to back up."; return }
    $dst = Join-Path ([Environment]::GetFolderPath("MyDocuments")) ("E33 save backup " + (Get-Date -Format "yyyy-MM-dd HHmmss"))
    Copy-Item $src $dst -Recurse
    Write-Host "Saves copied to $dst"
}
