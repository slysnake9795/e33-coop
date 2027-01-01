# Gets the co-op build from GitHub and installs it. Same command on both PCs, game closed.
# Where the build is already installed, it only checks it and makes sure auto-update is off.
#   powershell -ExecutionPolicy Bypass -File setup.ps1
# Update the three values below for a new build. A build file on GitHub expires after 14 days.
# Never creates remotetest.txt. Without settings.ini the mod's auto-update is "auto", which would install the original
# developer's version over this one, so "updates = off" is always written.
param(
    [string]$Name = "build-194",
    [string]$Run = "53079292449",
    [string]$Commit = "c5120d7d19b989e9949d89d7d1a98d1198874e02",
    [string]$Repo = "slysnake9795/e33-coop",
    [string]$Work = "$HOME\Downloads\e33coop",
    [string]$Win64 = ""
)
$ErrorActionPreference = "Stop"
function Stop-Here($text) { Write-Host "STOP: $text" -ForegroundColor Red; Write-Host "False"; exit 1 }
. (Join-Path $PSScriptRoot "common.ps1")

if (Get-Process "SandFall-Win64-Shipping" -ErrorAction SilentlyContinue) { Stop-Here "close the game first." }
if (-not $Win64) { $Win64 = Find-Game }
if (-not $Win64) { Stop-Here "Expedition 33 was not found. Install it from Steam on this PC and start it once." }

# 1. The build, from GitHub Actions: needs the gh tool and a GitHub login (any account).
$build = Join-Path $Work $Name
$info = Join-Path $build "build-info.txt"
if (-not (Test-Path $info)) {
    # gh writes messages to stderr, which Windows PowerShell would treat as an error with "Stop".
    $ErrorActionPreference = "Continue"
    $gh = (Get-Command gh -ErrorAction SilentlyContinue | Select-Object -First 1).Source
    $usual = "$env:ProgramFiles\GitHub CLI\gh.exe"
    if (-not $gh -and (Test-Path $usual)) { $gh = $usual }
    if (-not $gh) {
        if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Stop-Here "install the GitHub tool from https://cli.github.com, then paste the block again." }
        Write-Host "Installing the GitHub tool. Say yes if Windows asks."
        winget install --id GitHub.cli -e --source winget --accept-source-agreements --accept-package-agreements | Out-Host
        if (Test-Path $usual) { $gh = $usual } else { Stop-Here "the GitHub tool did not install. Get it from https://cli.github.com, then paste the block again." }
    }
    & $gh auth status --hostname github.com *> $null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Sign in to GitHub: copy the code shown below, press Enter, and type it in the browser."
        # "ssh" only so that gh doesn't set itself up in Git, which fails where Git isn't installed. No key is made or sent.
        & $gh auth login --hostname github.com --git-protocol ssh --skip-ssh-key --web
        & $gh auth status --hostname github.com *> $null   # gh can report an error after it has saved the sign-in
        if ($LASTEXITCODE -ne 0) { Stop-Here "the GitHub sign-in did not finish. Paste the block again." }
    }
    Write-Host "Downloading $Name..."
    $tmp = "$build-download"
    if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
    & $gh run download $Run --repo $Repo --name e33coop-mod --dir $tmp
    if ($LASTEXITCODE -ne 0) { Stop-Here "$Name could not be downloaded. See the message above." }
    $ErrorActionPreference = "Stop"
    if (Test-Path $build) { Remove-Item $build -Recurse -Force }
    Move-Item $tmp $build
}
if (-not (Test-Path $info) -or (Get-Content $info -Raw) -notmatch "mod=$Commit") { Stop-Here "$build is not the expected build." }
$build = (Resolve-Path $build).Path

# 2. What is installed now, compared file by file with the build.
function Get-Wrong {
    @(Get-ChildItem $build -Recurse -File | Where-Object { $_.Name -ne "build-info.txt" } | ForEach-Object {
        $rel = $_.FullName.Substring($build.Length + 1); $p = Join-Path $Win64 $rel
        if (-not (Test-Path $p) -or (Get-FileHash $p).Hash -ne (Get-FileHash $_.FullName).Hash) { $rel }
    })
}
$ue = Join-Path $Win64 "ue4ss"
$mod = Join-Path $ue "Mods/E33Coop"
$ini = Join-Path $mod "settings.ini"
$ready = (Test-Path (Join-Path $ue "UE4SS-settings.ini")) -and (Test-Path (Join-Path $ue "Mods/mods.txt")) -and -not (Get-Wrong)
Backup-Saves
if ($ready) { Write-Host "$Name is already installed here." }
else {
    # Files of another mod loader are moved aside. Our own older install is updated in place, its logs stay.
    $old = @("dwmapi.dll", "ue4ss" | ForEach-Object { Join-Path $Win64 $_ } | Where-Object { Test-Path $_ })
    if ($old -and -not (Test-Path $mod)) {
        $bak = Join-Path $Win64 ("e33coop-backup-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
        New-Item -ItemType Directory $bak | Out-Null
        foreach ($o in $old) { Move-Item $o $bak }
        Write-Host "The files of another mod were moved to $bak"
    }
    $base = Join-Path $PSScriptRoot "ue4ss"
    foreach ($f in Get-ChildItem $base -Recurse -File) {
        $p = Join-Path $ue $f.FullName.Substring($base.Length + 1)
        New-Item -ItemType Directory -Force (Split-Path $p) | Out-Null
        [IO.File]::WriteAllText($p, ([IO.File]::ReadAllText($f.FullName) -replace '\r?\n', "`r`n"), (New-Object System.Text.UTF8Encoding $false))
    }
    foreach ($n in "dwmapi.dll", "ue4ss") { Copy-Item (Join-Path $build $n) $Win64 -Recurse -Force }
    $bad = @(Get-Wrong)
    if ($bad) { Stop-Here "these files are missing or changed, often because of an antivirus: $($bad -join ', ')" }
    Write-Host "Installed in $Win64"
}
Set-UpdatesOff $ini

# 3. Checks.
$ok = Test-UpdatesOff $ini
Write-Host "Auto-update off: $ok"
if (-not (Select-String -Path (Join-Path $ue "Mods/mods.txt") -Pattern '^\s*E33Coop\s*:\s*1' -Quiet)) { $ok = $false; Write-Host "PROBLEM: E33Coop is not turned on in ue4ss\Mods\mods.txt" -ForegroundColor Yellow }
if (Test-Path (Join-Path $mod "remotetest.txt")) { $ok = $false; Write-Host "PROBLEM: there is a remotetest.txt in $mod" -ForegroundColor Yellow }
$others = @(Get-ModList $Win64) + @(Get-PakMods $Win64)
if ($others) { $ok = $false; Write-Host "PROBLEM: this PC has other mods, the two games may refuse to connect: $($others -join ', ')" -ForegroundColor Yellow }
Write-Host "On this PC now: $Name. The game's main menu has to show E33 Coop 0.6.35-b$($Name -replace '\D') on both PCs." -ForegroundColor Green
Write-Host "Compare this line on both PCs:  game $(Get-GameBuild $Win64)  mod $((Get-FileHash (Join-Path $mod 'dlls/main.dll')).Hash.Substring(0, 8))"
Write-Host $ok
