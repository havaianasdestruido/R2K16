# R2K16 build - Studio + shared core only (see PHASES.md). Windows.
# Configure + build with the windows preset, full log to a file, fail
# loudly with the first cause. -Check only verifies the toolchain.
# NOTE: legacy route is VS2019/v140_xp; this drives the modern CMake
# path and does not claim it compiles everything yet.
param([switch]$Check, [Parameter(ValueFromRemainingArguments=$true)][string[]]$Extra)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Build = Join-Path $Root 'build\windows'
$Log = Join-Path $Root 'build\build-studio-windows.log'
New-Item -ItemType Directory -Force (Join-Path $Root 'build') | Out-Null

if ($Check) {
  $miss = $false
  foreach ($t in 'cmake','ninja','git') {
    if (Get-Command $t -ErrorAction SilentlyContinue) { Write-Host "  ok      $t" }
    else { Write-Host "  MISSING $t - run scripts\bootstrap-windows.ps1"; $miss = $true }
  }
  if ($miss) { exit 1 } else { exit 0 }
}

$toolchain = @()
if ($env:VCPKG_ROOT) { $toolchain = @("-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake") }
Write-Host "preset: windows  build dir: $Build  log: $Log"
& cmake -S $Root -B $Build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo @toolchain @Extra 2>&1 |
  Tee-Object -FilePath $Log
if ($LASTEXITCODE -ne 0) {
  Write-Error "CONFIGURE FAILED. First error:"
  Select-String -Path $Log -Pattern 'CMake Error','error:' | Select-Object -First 1
  exit $LASTEXITCODE
}
$help = & cmake --build $Build --target help 2>$null
$target = @('RobloxStudio','Studio','roblox-studio') |
  Where-Object { $help -match "\b$_\b" } | Select-Object -First 1
if ($target) {
  Write-Host "target: $target"
  & cmake --build $Build --target $target --parallel 2>&1 | Tee-Object -FilePath $Log -Append
} else {
  Write-Warning "no Studio target found yet; building default target so errors surface."
  & cmake --build $Build --parallel 2>&1 | Tee-Object -FilePath $Log -Append
}
if ($LASTEXITCODE -ne 0) {
  Write-Error "BUILD FAILED. First error:"
  Select-String -Path $Log -Pattern 'error:','FAILED:' | Select-Object -First 1
  Write-Host "full log: $Log"
  exit $LASTEXITCODE
}
Write-Host "done. log: $Log"
