# Lists every fight (encounter) name the game knows, for -Encounter in repeat-fight.ps1.
#   powershell -ExecutionPolicy Bypass -File list-fights.ps1 [-Match potato]
# Adds a small temporary Lua mod, opens the game to the main menu, writes the list, closes the game, removes the mod.
# Needs UE4SS (installed with E33 Coop). No save is loaded. Close the game first; Steam open.
param(
    [string]$Match = "",
    [int]$TimeoutSec = 240,
    [string]$Out = "$env:PUBLIC\e33test\fights.txt",
    [string]$Win64 = "",
    [string]$SteamExe = ""
)
$ErrorActionPreference = "Stop"
$proc = "SandFall-Win64-Shipping"
if (-not $SteamExe) { $SteamExe = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamExe }
if (-not (Get-Process "steam" -ErrorAction SilentlyContinue)) { Write-Host "STOP: open Steam first."; exit 1 }
if (Get-Process $proc -ErrorAction SilentlyContinue) { Write-Host "STOP: close the game first."; exit 1 }
if (-not $Win64) {
    $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam").SteamPath
    $Win64 = Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+?)"' |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Replace('\\', '\') + "\steamapps\common\Expedition 33\Sandfall\Binaries\Win64" } |
        Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Win64 -or -not (Test-Path (Join-Path $Win64 "ue4ss\Mods"))) { Write-Host "STOP: UE4SS not found in the game folder."; exit 1 }

New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
Remove-Item $Out, "$Out.tmp" -ErrorAction SilentlyContinue
$mod = Join-Path $Win64 "ue4ss\Mods\E33ListFights"
New-Item -ItemType Directory -Force (Join-Path $mod "Scripts") | Out-Null
$lua = @'
local OUT = [[__OUT__]]
local PATH = "/Game/jRPGTemplate/Datatables/DT_jRPG_Encounters"
local tries = 0
local function dump()
    local dt = StaticFindObject(PATH .. ".DT_jRPG_Encounters")
    if not dt or not dt:IsValid() then
        LoadAsset(PATH)
        dt = StaticFindObject(PATH .. ".DT_jRPG_Encounters")
    end
    if not dt or not dt:IsValid() then error("encounter table not loaded") end
    local names = {}
    for _, n in pairs(dt:GetRowNames()) do
        names[#names + 1] = type(n) == "string" and n or n:ToString()
    end
    if #names == 0 then error("encounter table is empty") end
    table.sort(names)
    return table.concat(names, "\n")
end
local function attempt()
    tries = tries + 1
    local ok, res = pcall(dump)
    if not ok and tries < 8 then ExecuteInGameThreadWithDelay(5000, attempt) return end
    -- Written under another name first: the script waits for the finished file.
    local f = io.open(OUT .. ".tmp", "w")
    f:write(ok and res or ("ERROR: " .. tostring(res)), "\n")
    f:close()
    os.rename(OUT .. ".tmp", OUT)
end
ExecuteInGameThreadWithDelay(30000, attempt)
'@.Replace("__OUT__", $Out)
[IO.File]::WriteAllText((Join-Path $mod "Scripts\main.lua"), $lua)
[IO.File]::WriteAllText((Join-Path $mod "enabled.txt"), "")
try {
    Write-Host "Opening the game. Leave it alone: it closes by itself in about a minute."
    & $SteamExe -applaunch 1903340 -windowed -ResX=1280 -ResY=720
    $t0 = Get-Date
    while (-not (Test-Path $Out) -and ((Get-Date) - $t0).TotalSeconds -lt $TimeoutSec) { Start-Sleep 2 }
    # Main menu only, nothing to save.
    Get-Process $proc -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 5
} finally {
    Remove-Item $mod -Recurse -Force -ErrorAction SilentlyContinue
}
if (-not (Test-Path $Out)) { Write-Host "STOP: no list after $TimeoutSec s."; exit 1 }
$all = @(Get-Content $Out)
Write-Host "$($all.Count) fight names in $Out"
if ($Match) { $all | Where-Object { $_ -match $Match } }
