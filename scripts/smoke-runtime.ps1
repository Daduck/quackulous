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

# Verify OpenAL32.dll can actually load from RuntimeRoot (catches missing
# transitive DLLs such as fmtd.dll / fmt.dll without requiring audio hardware).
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

$openAlDllPath = (Resolve-Path -LiteralPath (Join-Path $RuntimeRoot "OpenAL32.dll")).Path
$loadFlags = [uint32]0x00001100 # LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
$handle = [Quackulous.NativeDllLoader]::LoadLibraryExW($openAlDllPath, [IntPtr]::Zero, $loadFlags)
if ($handle -eq [IntPtr]::Zero) {
  $win32Error = [System.Runtime.InteropServices.Marshal]::GetLastWin32Error()
  throw "Failed to load '$openAlDllPath' (Win32 error $win32Error / 0x$($win32Error.ToString('X8')))."
}
$null = [Quackulous.NativeDllLoader]::FreeLibrary($handle)
