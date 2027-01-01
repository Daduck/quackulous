param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [ValidateSet("default", "opengl2")]
  [string]$Renderer = "default",
  [switch]$TestIQM,
  [switch]$TestLighting,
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
  "+set", "sv_pure", "0",
  "+set", "vm_ui", "0",
  "+set", "vm_cgame", "0",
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
    "+set", "r_depthPrepass", "0",
    "+set", "r_dynamiclight", "1", "+set", "r_vertexLight", "0"
  )
}
if ($TestIQM) {
  . "$PSScriptRoot\write-iqm-fixture.ps1"
  Write-IqmFixture -Path (Join-Path $basePath "grid.iqm")
  . "$PSScriptRoot\write-md3-fixture.ps1"
  Write-Md3Fixture -Path (Join-Path $basePath "large.md3")
  $commands = @("wait 5", "testmodel grid.iqm 0.5", "wait 10",
    "testmodel large.md3 0.5", "wait 10")
  if ($TestLighting) {
    $commands += @("cg_debugParticles 3", "cg_debugTrails 2", "testPS smoke/spark",
      "wait 4", "testTS models/weapons/mdriver/fireTS 256", "wait 10")
  }
  $commands + "echo iqm-smoke-finished" |
    Set-Content -LiteralPath (Join-Path $basePath "iqm-smoke.cfg") -Encoding ASCII
  $clientArgs += @("+set", "activeAction", '"exec iqm-smoke.cfg"')
}
$mapCommand = if ($TestLighting) { "+devmap" } else { "+map" }
$clientArgs += @($mapCommand, $Map)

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
      if ($logText -match "entered the game" -and (!$TestIQM -or $logText -match "iqm-smoke-finished")) {
        $enteredGame = $true
        break
      }
    }

    Start-Sleep -Milliseconds 500
    $process.Refresh()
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
if ($TestIQM) {
  $requiredPatterns += @('testmodel grid\.iqm tag_back 3\.00 4\.00 10\.00',
    'Batched MD3 large\.md3 into [2-9]\d* surfaces', 'testmodel large\.md3 tag_back 2\.00 3\.00 8\.00',
    'iqm-smoke-finished')
}
if ($Renderer -eq "opengl2") {
  $requiredPatterns += 'loaded [1-9]\d* GLSL shaders'
}
if ($TestLighting) {
  $requiredPatterns += @(
    'Loaded 26 deluxemap sidecars for tremor',
    'Loaded HDR cubemap cubemaps/tremor/000\.dds \(16x16, 5 mips\)',
    'Rejected cubemap cubemaps/tremor/001\.dds, rendering in engine'
  )
  if ($TestIQM) {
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
