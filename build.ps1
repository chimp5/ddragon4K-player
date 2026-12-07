# Native Windows build of DoubleDragon4K.exe. Double-click build.bat, or:
#   powershell -ExecutionPolicy Bypass -File build.ps1 [-Zip roms\ddragonu.zip]
# Needs a MinGW-w64 C/C++ toolchain (gcc, g++, windres, strip). If none is on PATH it looks for LLVM-MinGW installed by
# winget and, if that is missing too, offers to install it (winget install MartinStorsjo.LLVM-MinGW.UCRT).
# The ROM set is checked and embedded by tools\embed_dd.ps1 (no Python needed).
param([string]$Zip = "roms\ddragonu.zip")
$ErrorActionPreference = "Stop"
trap { Write-Host ""; Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
Set-Location $PSScriptRoot

function Run($exe, [string[]]$argv) {
    & $exe @argv
    if ($LASTEXITCODE -ne 0) { throw "$exe failed ($LASTEXITCODE)" }
}
function Find-Toolchain {
    if (Get-Command gcc -ErrorAction SilentlyContinue) { return $true }
    $pkgs = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    $bin = Get-ChildItem $pkgs -Directory -Filter "MartinStorsjo.LLVM-MinGW*" -ErrorAction SilentlyContinue |
           ForEach-Object { Get-ChildItem $_.FullName -Directory } | ForEach-Object { Join-Path $_.FullName "bin" } |
           Where-Object { Test-Path (Join-Path $_ "gcc.exe") } | Select-Object -First 1
    if ($bin) { $env:PATH = "$bin;$env:PATH"; return $true }
    return $false
}

if (-not (Test-Path $Zip)) {
    # no ddragonu.zip: a merged ddragon.zip (or a zip with another name) also holds the US set, so take any zip in roms
    $any = Get-ChildItem "roms\*.zip" -ErrorAction SilentlyContinue | Sort-Object { $_.Name -notlike "ddragon*" }, Name | Select-Object -First 1
    if (-not $any) { throw "Put the MAME 'ddragonu' ROM set (ddragonu.zip, or a merged ddragon.zip) in the roms folder first (the zip itself, don't unpack it)." }
    $Zip = $any.FullName
    Write-Host "Using ROM zip $($any.Name)"
}
if (-not (Find-Toolchain)) {
    Write-Host "No C compiler found. Double Dragon 4K needs a free MinGW-w64 toolchain (LLVM-MinGW, about 150 MB)."
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw "winget isn't available. Install LLVM-MinGW from https://github.com/mstorsjo/llvm-mingw/releases (ucrt x86_64), add its bin folder to PATH, then run this again."
    }
    $ans = Read-Host "Install it now with winget? [Y/n]"
    if ($ans -and $ans -notmatch '^[Yy]') { throw "Cancelled. Install a MinGW-w64 toolchain and run this again." }
    & winget install -e --id MartinStorsjo.LLVM-MinGW.UCRT --accept-source-agreements
    if (-not (Find-Toolchain)) { throw "The toolchain was installed but gcc wasn't found. Open a new window and run build.bat again." }
}
Write-Host "Using $((Get-Command gcc).Source)"

# (re)generate the embedded ROM data when it is missing or older than the zip
if (-not (Test-Path "src\dddata.c") -or (Get-Item $Zip).LastWriteTime -gt (Get-Item "src\dddata.c").LastWriteTime) {
    Run "powershell" @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "tools\embed_dd.ps1", $Zip, "src")
}
$obj = "build\win"
New-Item -ItemType Directory -Force $obj | Out-Null
Get-ChildItem "$obj\*.o" -ErrorAction SilentlyContinue | Remove-Item
Write-Host "Compiling..."
Push-Location src; Run "windres" @("app.rc", "-O", "coff", "-o", "..\$obj\app_res.o"); Pop-Location
foreach ($f in "m6809", "m6801", "dd", "win_dd", "dddata") {
    Run "gcc" @("-O2", "-c", "src\$f.c", "-o", "$obj\$f.o")
}
foreach ($f in "ym2151w", "ymfm\ymfm_opm") {
    $base = Split-Path $f -Leaf
    Run "g++" @("-O2", "-std=c++14", "-c", "src\$f.cpp", "-o", "$obj\$base.o")
}
$objs = Get-ChildItem "$obj\*.o" | ForEach-Object { $_.FullName }
Run "g++" (@("-O2", "-mwindows", "-static", "-static-libgcc", "-static-libstdc++", "-o", "DoubleDragon4K.exe") + $objs + @("-lopengl32", "-lwinmm", "-lgdi32", "-luser32", "-lm"))
Run "strip" @("DoubleDragon4K.exe")
Write-Host ""
Write-Host "Built DoubleDragon4K.exe ($([math]::Round((Get-Item DoubleDragon4K.exe).Length / 1KB)) KB). It contains the game ROMs: keep it for yourself, don't share it."
