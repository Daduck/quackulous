param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [Parameter(Mandatory = $true)]
  [string]$Arch,
  [string]$RequireServer = "1",
  [string]$RequireOpenGL2 = "0"
)

$ErrorActionPreference = "Stop"

$requiredFiles = @(
  (Join-Path $RuntimeRoot "tremulous.$Arch.exe"),
  (Join-Path $RuntimeRoot "renderer_opengl1_${Arch}.dll"),
  (Join-Path $RuntimeRoot "OpenAL32.dll"),
  (Join-Path $RuntimeRoot "opus.dll"),
  (Join-Path $RuntimeRoot "ogg.dll"),
  (Join-Path $RuntimeRoot "jpeg62.dll"),
  (Join-Path $RuntimeRoot "base\cgame$Arch.dll"),
  (Join-Path $RuntimeRoot "base\game$Arch.dll"),
  (Join-Path $RuntimeRoot "base\ui$Arch.dll"),
  (Join-Path $RuntimeRoot "base\ui\main.menu"),
  (Join-Path $RuntimeRoot "base\configs\classes\builder.cfg"),
  (Join-Path $RuntimeRoot "server.cfg")
)

if ($RequireServer -eq "1") {
  $requiredFiles += Join-Path $RuntimeRoot "tremded.$Arch.exe"
}

if ($RequireOpenGL2 -eq "1") {
  $requiredFiles += Join-Path $RuntimeRoot "renderer_opengl2_${Arch}.dll"
}

$missing = @($requiredFiles | Where-Object { -not (Test-Path $_) })

# Dynamic vcpkg dependencies are staged via TARGET_RUNTIME_DLLS; some DLL names differ between Debug and Release.
$configDependentDllGroups = @(
  @("SDL2d.dll", "SDL2.dll"),
  @("zlibd1.dll", "zlib1.dll"),
  @("libcurl-d.dll", "libcurl.dll")
)

foreach ($group in $configDependentDllGroups) {
  $candidates = @($group | ForEach-Object { Join-Path $RuntimeRoot $_ })
  if (-not ($candidates | Where-Object { Test-Path $_ })) {
    $missing += ($candidates -join " or ")
  }
}
if ($missing.Count -gt 0) {
  Write-Error ("Missing runtime artifacts:`n" + ($missing -join "`n"))
}
