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
  (Join-Path $RuntimeRoot "base\gfx\2d\damage-arcs.png"),
  (Join-Path $RuntimeRoot "base\ui\main.menu"),
  (Join-Path $RuntimeRoot "base\ui\joinserver.menu"),
  (Join-Path $RuntimeRoot "base\ui\createserver.menu"),
  (Join-Path $RuntimeRoot "base\ui\ingame_options.menu"),
  (Join-Path $RuntimeRoot "base\ui\ingame_style.h"),
  (Join-Path $RuntimeRoot "base\ui\ingame_selector.h"),
  (Join-Path $RuntimeRoot "base\scripts\flipbooks.cfg"),
  (Join-Path $RuntimeRoot "base\scripts\flame-atlas.shader"),
  (Join-Path $RuntimeRoot "base\fonts\default.ttf"),
  (Join-Path $RuntimeRoot "base\fonts\OFL.txt"),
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
  @("freetyped.dll", "freetype.dll"),
  @("libzd.dll", "libz.dll"),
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

# Load the dependency chains without initializing audio or creating a GL context.
if (-not ("Quackulous.NativeDllLoader" -as [type])) {
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

namespace Quackulous {
  public static class NativeDllLoader {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr LoadLibraryExW(string lpLibFileName, IntPtr hFile, uint dwFlags);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool FreeLibrary(IntPtr hLibModule);
  }
}
"@
}

$loadFlags = [uint32]0x00001100 # LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
$dlls = @("OpenAL32.dll", "renderer_opengl1_${Arch}.dll")
if ($RequireOpenGL2 -eq "1") {
  $dlls += "renderer_opengl2_${Arch}.dll"
}
foreach ($dll in $dlls) {
  $path = (Resolve-Path -LiteralPath (Join-Path $RuntimeRoot $dll)).Path
  $handle = [Quackulous.NativeDllLoader]::LoadLibraryExW($path, [IntPtr]::Zero, $loadFlags)
  if ($handle -eq [IntPtr]::Zero) {
    $win32Error = [System.Runtime.InteropServices.Marshal]::GetLastWin32Error()
    throw "Failed to load '$path' (Win32 error $win32Error / 0x$($win32Error.ToString('X8')))."
  }
  $null = [Quackulous.NativeDllLoader]::FreeLibrary($handle)
}
