param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [ValidateSet("default", "opengl2")]
  [string]$Renderer = "default",
  [switch]$TestIQM,
  [switch]$TestLighting,
  [switch]$TestDefense,
  [switch]$TestHost,
  [switch]$TestUHD,
  [string]$Map = "tremor",
  [int]$StartupTimeoutSeconds = 45,
  [int]$ShutdownTimeoutSeconds = 15
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$runtimeRootPath = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$launchWorkingDirectory = (Resolve-Path -LiteralPath (Join-Path $runtimeRootPath "..\\..")).Path
$clientExe = Join-Path $runtimeRootPath "tremulous.x86_64.exe"
$homeRoot = Join-Path $runtimeRootPath "testhome\startup-$Renderer"
if ($TestLighting) {
  if ($Renderer -ne "opengl2" -or $Map -ne "tremor") {
    throw "Lighting fixtures require OpenGL2 and the stock Tremor BSP."
  }
  $homeRoot = Join-Path $runtimeRootPath "testhome\lighting-opengl2"
}
if ($TestDefense) {
  $homeRoot = Join-Path $runtimeRootPath "testhome\base-defense"
}
if ($TestHost) {
  if ($TestIQM -or $TestLighting -or $TestDefense -or $PSBoundParameters.ContainsKey('Map')) {
    throw "Host smoke uses the first stock arena and a separate test profile."
  }
  $homeRoot = Join-Path $runtimeRootPath "testhome\host-$Renderer"
  $Map = "atcs"
}
if ($TestUHD) {
  $homeRoot += "-uhd"
}
$basePath = Join-Path $homeRoot "base"
$logPath = Join-Path $basePath "qconsole.log"
$pidFilePath = Join-Path $homeRoot "tremulous.pid"

$rendererCvar = if ($Renderer -eq "opengl2") { "opengl2" } else { "opengl1" }

if (-not (Test-Path -LiteralPath $clientExe)) {
  throw "Client executable not found at '$clientExe'."
}

New-Item -ItemType Directory -Path $basePath -Force | Out-Null

if (Test-Path -LiteralPath $logPath) {
  Remove-Item -LiteralPath $logPath -Force
}

if (Test-Path -LiteralPath $pidFilePath) {
  Remove-Item -LiteralPath $pidFilePath -Force
}

$clientArgs = @(
  "+set", "fs_basepath", $runtimeRootPath,
  "+set", "fs_homepath", $homeRoot,
  "+set", "cl_renderer", $rendererCvar,
  "+set", "logfile", "2",
  "+set", "com_abnormalExit", "0",
  "+set", "com_introplayed", "1",
  "+set", "s_initsound", "0",
  "+set", "sv_pure", $(if ($TestHost) { "1" } else { "0" }),
  "+set", "vm_ui", "0",
  "+set", "vm_cgame", $(if ($TestHost) { "2" } else { "0" }),
  "+set", "vm_game", "0",
  "+set", "r_ignoreGLErrors", "0",
  "+set", "r_fullscreen", "0"
)

if ($TestLighting) {
  . "$PSScriptRoot\write-lighting-fixture.ps1"
  Write-LightingFixture -BasePath $basePath
  $clientArgs += @(
    "+set", "r_deluxeMapping", "1", "+set", "r_mergeLightmaps", "0",
    "+set", "r_hdr", "1", "+set", "r_ext_compressed_textures", "0",
    "+set", "r_cubeMapping", "1", "+set", "r_cubemapSize", "16",
    "+set", "r_depthPrepass", "0", "+set", "r_textureMode", "GL_LINEAR",
    "+set", "r_dynamiclight", "1", "+set", "r_vertexLight", "0"
  )
}
if ($TestIQM) {
  . "$PSScriptRoot\write-iqm-fixture.ps1"
  Write-IqmFixture -Path (Join-Path $basePath "grid.iqm")
  . "$PSScriptRoot\write-md3-fixture.ps1"
  Write-Md3Fixture -Path (Join-Path $basePath "large.md3")
  $commands = @("wait 5", "testmodel grid.iqm 0.75", "wait 4",
    "testmodel grid.iqm 0.5", "wait 10",
    "testmodel large.md3 0.5", "wait 10")
  if ($TestLighting) {
    $clientArgs += @("+set", "cg_debugParticles", "1")
    $commands += @("cg_debugParticles 3", "testPS models/weapons/grenade/impactTrailPS",
      "wait 12", "destroyTestPS", "cg_debugTrails 2", "testPS smoke/spark",
      "wait 4", "testTS models/weapons/mdriver/fireTS 256", "wait 10")
  }
  $commands + "echo iqm-smoke-finished" |
    Set-Content -LiteralPath (Join-Path $basePath "iqm-smoke.cfg") -Encoding ASCII
  $clientArgs += @("+set", "activeAction", '"exec iqm-smoke.cfg"')
}
if ($TestDefense) {
  # Tremor's reactor is west of the spawn pads. Fire a short burst using
  # ordinary weapon inputs, then let an unmodified construction kit repair it.
  $clientArgs += @(
    "+set", "g_debugBots", "1", "+set", "g_bot_count", "0",
    "+set", "g_friendlyBuildableFire", "1", "+set", "net_ip", "127.0.0.1",
    "+set", "net_port", "27965", "+set", "com_maxfps", "125",
    "+set", "r_mode", "4", "+set", "activeAction", '"exec defense.cfg"'
  )
  @("fixedtime 25", "wait 15", "team humans", "wait 25", "class rifle", "wait 115",
    "addbot Guard humans", "wait 35", "say_team bots attack", "wait 45",
    "setviewpos -806 -92 38 180", "wait 25", "+attack", "wait 24", "-attack",
    "wait 5", "addbot Engineer humans builder", "wait 320", "say_team bots auto",
    "wait 950", "echo defense-finished") |
    Set-Content -LiteralPath (Join-Path $basePath "defense.cfg") -Encoding ASCII
}
if ($TestUHD) {
  $clientArgs += @("+set", "r_mode", "-1", "+set", "r_width", "3840", "+set", "r_height", "2160")
} elseif ($TestHost) {
  $clientArgs += @("+set", "r_mode", "-1", "+set", "r_width", "1280", "+set", "r_height", "720")
}
if ($TestHost) {
  # Exercise the shipped menu action without sending mouse events to the desktop.
  # Only the test profile gets a copy that runs the action after arena selection.
  $menu = Get-Content -Raw -LiteralPath (Join-Path $runtimeRootPath "base\ui\createserver.menu")
  if ($menu -notmatch 'action\s*\{\s*(uiScript StartLocal)\s*\}' -or !$menu.Contains("uiScript loadArenas;")) {
    throw "Missing local host action or map initialization in createserver.menu."
  }
  $action = $Matches[1]
  $uiPath = Join-Path $basePath "ui"
  New-Item -ItemType Directory -Force -Path $uiPath | Out-Null
  $menu.Replace("uiScript loadArenas;", "uiScript loadArenas; $action;") |
    Set-Content -Encoding ASCII -LiteralPath (Join-Path $uiPath "createserver.menu")
  # Start in pure mode with a stale selection and a compiled cgame preference.
  $clientArgs += @("+set", "ui_selectedMap", "9999", "+set", "net_ip", "127.0.0.1",
    "+set", "net_enabled", "1", "+set", "net_port", "27985",
    "+set", "com_maxfps", "8", "+set", "r_ext_multisample", "0",
    "+set", "activeAction", '"wait 6; quit"', "+wait", "5", "+menu", "createserver")
} else {
  $mapCommand = if ($TestLighting -or $TestDefense) { "+devmap" } else { "+map" }
  $clientArgs += @($mapCommand, $Map)
}

$process = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $launchWorkingDirectory -WindowStyle Hidden -PassThru

$startupDeadline = (Get-Date).AddSeconds($StartupTimeoutSeconds)
$logText = ""
$enteredGame = $false

try {
  while ((Get-Date) -lt $startupDeadline) {
    if ($process.HasExited) {
      break
    }

    if (Test-Path -LiteralPath $logPath) {
      $logText = Get-Content -LiteralPath $logPath -Raw
      if ($logText -match 'fatal crashed:|Sys_Error:|recursive error after:') {
        throw "Startup smoke failed during initialization. See '$logPath'."
      }
      if ($logText -match "entered the game" -and
          (!$TestIQM -or $logText -match "iqm-smoke-finished") -and
          (!$TestDefense -or $logText -match "defense-finished")) {
        $enteredGame = $true
        break
      }
    }

    Start-Sleep -Milliseconds 500
    $process.Refresh()
  }

  if ($TestHost) {
    if (!$process.WaitForExit($ShutdownTimeoutSeconds * 1000) -or $process.ExitCode -ne 0) {
      throw "Host smoke did not exit cleanly. See '$logPath'."
    }
  }
  if (-not $process.HasExited) {
    $process.Refresh()
    if ($process.MainWindowHandle -ne 0) {
      $null = $process.CloseMainWindow()
      if (-not $process.WaitForExit($ShutdownTimeoutSeconds * 1000)) {
        Stop-Process -Id $process.Id -Force
        $process.WaitForExit()
      }
    }
    else {
      Stop-Process -Id $process.Id -Force
      $process.WaitForExit()
    }
  }
}
finally {
  if (-not $process.HasExited) {
    Stop-Process -Id $process.Id -Force
    $process.WaitForExit()
  }

  if (Test-Path -LiteralPath $pidFilePath) {
    Remove-Item -LiteralPath $pidFilePath -Force
  }
}

if (-not (Test-Path -LiteralPath $logPath)) {
  throw "Startup smoke test did not produce '$logPath'."
}

$logText = Get-Content -LiteralPath $logPath -Raw

if (-not $enteredGame -and $logText -notmatch "entered the game") {
  throw "Startup smoke test never reached local gameplay. See '$logPath'."
}

$requiredPatterns = @(
  "----- Client Initialization Complete -----",
  $(if ($Renderer -eq "opengl2") { 'Trying to load "renderer_opengl2_x86_64\.dll"' } else { 'Trying to load "renderer_opengl1_x86_64\.dll"' }),
  "Loading DLL file: .*uix86_64\.dll",
  "Loading DLL file: .*gamex86_64\.dll",
  "Loading DLL file: .*cgamex86_64\.dll",
  "UI menu file 'ui/ingame\.txt' loaded",
  "Server: $([Regex]::Escape($Map))",
  "map-$([Regex]::Escape($Map))-1\.1\.0\.pk3",
  "entered the game"
)
if ($TestHost) {
  $requiredPatterns += @('arenas parsed', 'Client Shutdown \(Client quit\)')
}
if ($TestUHD) {
  $requiredPatterns += 'MODE:\s*(?:-1,\s*)?3840\s*x\s*2160\s+windowed'
}
if ($TestIQM) {
  $requiredPatterns += @('testmodel grid\.iqm tag_back 4\.23 2\.46 8\.00',
    'testmodel grid\.iqm tag_back 5\.46 0\.27 10\.00',
    'Batched MD3 large\.md3 into [2-9]\d* surfaces', 'testmodel large\.md3 tag_back 2\.00 3\.00 8\.00',
    'iqm-smoke-finished')
}
if ($TestDefense) {
  $requiredPatterns += @('BotStrategy: team=humans mode=attack reason=order',
    '(?s)BotStrategy: team=humans mode=defend reason=core.*BotStrategy: team=humans mode=attack reason=auto',
    'BotRepair: Engineer reactor (\d+)/\1\b', 'BotOrder: team=humans order=auto', 'defense-finished')
}
if ($Renderer -eq "opengl2") {
  $requiredPatterns += 'loaded [1-9]\d* GLSL shaders'
}
if ($TestLighting) {
  $requiredPatterns += @(
    'Loaded 26 deluxemap sidecars for tremor',
    'Using trilinear roughness mips for HDR cubemap cubemaps/tremor/000\.dds',
    'Loaded HDR cubemap cubemaps/tremor/000\.dds \(16x16, 5 mips\)',
    'Rejected cubemap cubemaps/tremor/001\.dds, rendering in engine',
    'Rejected cubemap cubemaps/tremor/002\.dds, rendering in engine',
    'Rejected cubemap cubemaps/tremor/003\.dds, rendering in engine',
    'Rejected cubemap cubemaps/tremor/004\.dds, rendering in engine'
  )
  if ($TestIQM) {
    if (Test-Path -LiteralPath (Join-Path $runtimeRootPath "base\gfx\flame\atlas.tga")) {
      $requiredPatterns += @('Flipbook gfx/flame/atlas: 23 frames \(8x4\)',
        'Flipbook gfx/flame/atlas: frame ([2-9]|1\d|2[0-3])/23')
    } else {
      $requiredPatterns += 'Flipbook gfx/flame/atlas: fallback to 23 shaders'
    }
    $requiredPatterns += @('realLight: [1-9]\d* of [1-9]\d* dynamic lights',
      'Ribbon models/weapons/mdriver/fireTS: 8 segments lit')
  }
}

foreach ($pattern in $requiredPatterns) {
  if ($logText -notmatch $pattern) {
    throw "Startup smoke test is missing expected log pattern '$pattern'. See '$logPath'."
  }
}

$forbiddenPatterns = @(
  "Loading vm file vm/ui\.qvm",
  "Loading vm file vm/cgame\.qvm",
  "Loading vm file vm/game\.qvm",
  "Client fatal crashed:",
  "Server fatal crashed:",
  "Server crashed:",
  "ERROR: ui/.*\.menu",
  "ERROR: failed to parse models/weapons/.*\.cfg",
  "glGetError\(\) = 0x",
  "Mismatched REF_API_VERSION",
  "R_RegisterMD3: invalid or oversized mesh",
  "RB_CheckOverflow:",
  "Sys_Error:",
  "recursive error after:"
)

foreach ($pattern in $forbiddenPatterns) {
  if ($logText -match $pattern) {
    throw "Startup smoke test hit forbidden log pattern '$pattern'. See '$logPath'."
  }
}
