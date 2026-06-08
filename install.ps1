#Requires -Version 5.1
# RTF Framework Installer
# Run once from the repo root to install RTF system-wide.

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RTF_INSTALL = "C:\rtf"
$CMAKE       = "C:\Program Files\CMake\bin\cmake.exe"

# Color helpers
function Write-Ok   { param($msg) Write-Host $msg -ForegroundColor Green  }
function Write-Info { param($msg) Write-Host $msg -ForegroundColor Cyan   }
function Write-Warn { param($msg) Write-Host $msg -ForegroundColor Yellow }
function Write-Err  { param($msg) Write-Host $msg -ForegroundColor Red    }
function Write-Bold { param($msg) Write-Host $msg -ForegroundColor White  }
function Write-Step { param($n, $msg) Write-Host "  [$n] $msg" -ForegroundColor Cyan }

# Banner
Write-Host ""
Write-Bold "  =========================================="
Write-Bold "      RTF Framework Installer"
Write-Bold "  =========================================="
Write-Host ""
Write-Info "  Installing RTF to $RTF_INSTALL ..."
Write-Host ""

# Step 1: Verify cmake
Write-Step "1/6" "Checking cmake..."

if (-not (Test-Path $CMAKE)) {
    $found = (Get-Command cmake -ErrorAction SilentlyContinue)
    if ($found) {
        $CMAKE = $found.Source
        Write-Info "       cmake found at: $CMAKE"
    } else {
        Write-Err ""
        Write-Err "  ERROR: cmake not found."
        Write-Err "  Expected: C:\Program Files\CMake\bin\cmake.exe"
        Write-Err "  Download CMake from https://cmake.org/download/"
        Write-Host ""
        exit 1
    }
} else {
    Write-Info "       cmake: $CMAKE"
}

# Step 2: CMake configure
Write-Step "2/6" "Configuring build (Release)..."

& $CMAKE -S . -B build -G "Visual Studio 17 2022" -A x64
if ($LASTEXITCODE -ne 0) {
    Write-Err "  ERROR: cmake configure failed (exit code $LASTEXITCODE)."
    Write-Err "  Make sure Visual Studio 2022 with C++ workload is installed."
    exit 1
}
Write-Ok "       Configure succeeded."

# Step 3: CMake build
Write-Step "3/6" "Building RTF (Release)..."

& $CMAKE --build build --config Release
if ($LASTEXITCODE -ne 0) {
    Write-Err "  ERROR: cmake build failed (exit code $LASTEXITCODE)."
    exit 1
}
Write-Ok "       Build succeeded."

# Step 4: Create install directories
Write-Step "4/6" "Creating install directories..."

foreach ($dir in @("$RTF_INSTALL\include", "$RTF_INSTALL\lib", "$RTF_INSTALL\bin", "$RTF_INSTALL\cmake")) {
    New-Item -ItemType Directory -Force $dir | Out-Null
}
Write-Info "       $RTF_INSTALL\include"
Write-Info "       $RTF_INSTALL\lib"
Write-Info "       $RTF_INSTALL\bin"
Write-Info "       $RTF_INSTALL\cmake"

# Step 5: Copy build artefacts
Write-Step "5/6" "Installing files..."

# Headers
Copy-Item -Recurse -Force "$PSScriptRoot\include\rtf" "$RTF_INSTALL\include\"
Write-Info "       Copied headers  -> $RTF_INSTALL\include\rtf"

# Library
$libSrc = "$PSScriptRoot\build\Release\rtf.lib"
if (-not (Test-Path $libSrc)) {
    Write-Err "  ERROR: $libSrc not found."
    exit 1
}
Copy-Item -Force $libSrc "$RTF_INSTALL\lib\rtf.lib"
Write-Info "       Copied library  -> $RTF_INSTALL\lib\rtf.lib"

# CMake config
$cmakeConfig = 'add_library(rtf STATIC IMPORTED GLOBAL)' + "`r`n" +
               'set_target_properties(rtf PROPERTIES' + "`r`n" +
               '    IMPORTED_LOCATION             "C:/rtf/lib/rtf.lib"' + "`r`n" +
               '    INTERFACE_INCLUDE_DIRECTORIES "C:/rtf/include"' + "`r`n" +
               '    INTERFACE_COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX"' + "`r`n" +
               '    INTERFACE_LINK_LIBRARIES      "Ws2_32"' + "`r`n" +
               ')' + "`r`n" +
               'set(rtf_FOUND TRUE)' + "`r`n"
Set-Content -Path "$RTF_INSTALL\cmake\rtf-config.cmake" -Value $cmakeConfig -Encoding utf8
Write-Info "       Wrote cmake     -> $RTF_INSTALL\cmake\rtf-config.cmake"

# CLI tool
$cliSrc = "$PSScriptRoot\tools\rtf.ps1"
if (-not (Test-Path $cliSrc)) {
    Write-Err "  ERROR: tools\rtf.ps1 not found at $cliSrc"
    exit 1
}
Copy-Item -Force $cliSrc "$RTF_INSTALL\bin\rtf.ps1"
Write-Info "       Copied CLI      -> $RTF_INSTALL\bin\rtf.ps1"

# Version file
Set-Content -Path "$RTF_INSTALL\version.txt" -Value "1.0.0" -Encoding utf8
Write-Info "       Wrote version   -> $RTF_INSTALL\version.txt"

# Step 6: Register PATH
Write-Step "6/6" "Registering C:\rtf\bin in system PATH..."

try {
    $currentPath = [System.Environment]::GetEnvironmentVariable("PATH", "Machine")
    if ($currentPath -notlike "*C:\rtf\bin*") {
        [System.Environment]::SetEnvironmentVariable("PATH", "$currentPath;C:\rtf\bin", "Machine")
        Write-Ok "       Added C:\rtf\bin to system PATH."
        Write-Warn "       NOTE: Restart your terminal for PATH changes to take effect."
    } else {
        Write-Info "       C:\rtf\bin already in system PATH."
    }
} catch {
    Write-Warn "       Could not update system PATH (requires Administrator)."
    Write-Warn "       Add C:\rtf\bin to your PATH manually, or re-run as Administrator."
}

# Done
Write-Host ""
Write-Host "  ==========================================" -ForegroundColor Green
Write-Ok   "  RTF Framework installed successfully!"
Write-Host "  ==========================================" -ForegroundColor Green
Write-Host ""
Write-Bold "  Usage:"
Write-Host "    rtf new my-app          " -NoNewline -ForegroundColor Cyan
Write-Host "Create a new project"           -ForegroundColor Gray
Write-Host "    rtf new my-app --rest   " -NoNewline -ForegroundColor Cyan
Write-Host "REST API template"              -ForegroundColor Gray
Write-Host "    rtf new my-app --rt     " -NoNewline -ForegroundColor Cyan
Write-Host "Real-time server template"      -ForegroundColor Gray
Write-Host "    rtf build               " -NoNewline -ForegroundColor Cyan
Write-Host "Build current project"          -ForegroundColor Gray
Write-Host "    rtf run                 " -NoNewline -ForegroundColor Cyan
Write-Host "Build and run"                  -ForegroundColor Gray
Write-Host "    rtf clean               " -NoNewline -ForegroundColor Cyan
Write-Host "Clean build output"             -ForegroundColor Gray
Write-Host ""
Write-Warn "  Restart your terminal, then try: rtf new my-app"
Write-Host ""
