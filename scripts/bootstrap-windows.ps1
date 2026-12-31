# R2K16 bootstrap - Windows (performance primary; official native support).
# Installs VS2022 Build Tools + CMake + Ninja via winget (Chocolatey
# fallback) and library dependencies via vcpkg. Idempotent. -Check only
# reports, installs nothing.
#
# HONEST NOTE: the legacy Windows build is documented against VS2019 +
# the v140_xp toolset with manually built Boost/Qt 4.8.5. This script
# prepares the modern toolchain the CMake path is moving to; it does
# NOT claim VS2022 compiles the whole legacy codebase today. The
# v140_xp route stays documented in docs/bootstrap.md.
param([switch]$Check)
$ErrorActionPreference = 'Stop'
function Say($m) { Write-Host $m }
function Die($m) { Write-Error "bootstrap-windows: $m"; exit 1 }

$WingetPkgs = @(
  'Microsoft.VisualStudio.2022.BuildTools',
  'Kitware.CMake',
  'Ninja-build.Ninja',
  'Git.Git'
)
# vcpkg ports matching what the CMake modules look for.
$VcpkgPorts = @('boost','openssl','curl','sdl2','zlib','tbb','openal-soft','libpng','freetype','fontconfig')

function Test-Tool($name) {
  $c = Get-Command $name -ErrorAction SilentlyContinue
  if ($c) { Say "  ok      $name"; return $true }
  Say "  MISSING $name"; return $false
}
function Invoke-Check {
  $miss = $false
  foreach ($t in 'cmake','ninja','git','cl') { if (-not (Test-Tool $t)) { $miss = $true } }
  if ($env:VCPKG_ROOT -and (Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) { Say "  ok      vcpkg ($env:VCPKG_ROOT)" }
  else { Say "  MISSING vcpkg (VCPKG_ROOT unset or vcpkg.exe absent)"; $miss = $true }
  return (-not $miss)
}
if ($Check) {
  Say "check only, nothing will be installed:"
  if (Invoke-Check) { Say "all present." } else { Say "some missing - run without -Check to install." }
  exit 0
}

if (Get-Command winget -ErrorAction SilentlyContinue) {
  foreach ($p in $WingetPkgs) {
    Say "+ winget install --id $p --exact --accept-source-agreements --accept-package-agreements"
    winget install --id $p --exact --accept-source-agreements --accept-package-agreements --silent
    # winget returns non-zero when already installed; that is fine (idempotent).
  }
  Say "NOTE: VS2022 Build Tools still needs the 'Desktop development with C++' workload;"
  Say "      if cl.exe is missing, add it in the Visual Studio Installer."
} elseif (Get-Command choco -ErrorAction SilentlyContinue) {
  Say "+ choco install -y visualstudio2022buildtools cmake ninja git"
  choco install -y visualstudio2022buildtools cmake ninja git
} else {
  Die "neither winget nor Chocolatey found. Install App Installer (winget) from the Microsoft Store, then re-run."
}

if (-not $env:VCPKG_ROOT) {
  $env:VCPKG_ROOT = Join-Path $env:USERPROFILE 'vcpkg'
  Say "VCPKG_ROOT unset; using $env:VCPKG_ROOT (set it permanently in your environment)"
}
if (-not (Test-Path "$env:VCPKG_ROOT\vcpkg.exe")) {
  Say "+ git clone https://github.com/microsoft/vcpkg $env:VCPKG_ROOT"
  git clone https://github.com/microsoft/vcpkg $env:VCPKG_ROOT
  Say "+ $env:VCPKG_ROOT\bootstrap-vcpkg.bat -disableMetrics"
  & "$env:VCPKG_ROOT\bootstrap-vcpkg.bat" -disableMetrics
}
Say "+ vcpkg install $($VcpkgPorts -join ' ')"
& "$env:VCPKG_ROOT\vcpkg.exe" install @VcpkgPorts
if ($LASTEXITCODE -ne 0) { Die "vcpkg install failed; debug the command above." }
Say "done. Next: scripts\build-studio.ps1"
