param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [Parameter(Mandatory = $true)]
  [ValidateSet("renderer", "renderer-opengl2", "filesystem-network", "audio", "audio-openal")]
  [string]$Module,
  [int]$CustomWidth = 0,
  [int]$CustomHeight = 0,
  [int]$Fullscreen = 0,
  [string]$ModeRegex = "",
  [string]$Map = "tremor",
  [int]$StartupTimeoutSeconds = 45,
  [int]$ShutdownTimeoutSeconds = 15
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$runtimeRootPath = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$launchWorkingDirectory = (Resolve-Path -LiteralPath (Join-Path $runtimeRootPath "..\\..")).Path
$clientExe = Join-Path $runtimeRootPath "tremulous.x86_64.exe"
$homeRoot = Join-Path $runtimeRootPath "testhome\\$Module"
$homeBase = Join-Path $homeRoot "base"
$logPath = Join-Path $homeBase "qconsole.log"
$pidFilePath = Join-Path $homeRoot "tremulous.pid"

$rendererCvar = if ($Module -eq "renderer-opengl2") { "opengl2" } else { "opengl1" }

if (-not (Test-Path -LiteralPath $clientExe)) {
  throw "Client executable not found at '$clientExe'."
}

New-Item -ItemType Directory -Path $homeBase -Force | Out-Null

if (Test-Path -LiteralPath $logPath) {
  Remove-Item -LiteralPath $logPath -Force
}

if (Test-Path -LiteralPath $pidFilePath) {
  Remove-Item -LiteralPath $pidFilePath -Force
}

$soundInit = if ($Module -in @("audio", "audio-openal")) { "1" } else { "0" }
$useOpenAL = if ($Module -eq "audio-openal") { "1" } else { "0" }
$clientArgs = @(
  "+set", "fs_basepath", $runtimeRootPath,
  "+set", "fs_homepath", $homeRoot,
  "+set", "cl_renderer", $rendererCvar,
  "+set", "logfile", "2",
  "+set", "com_abnormalExit", "0",
  "+set", "com_introplayed", "1",
  "+set", "sv_pure", "0",
  "+set", "vm_ui", "0",
  "+set", "vm_cgame", "0",
  "+set", "vm_game", "0",
  "+set", "r_fullscreen", "$Fullscreen",
  "+set", "r_width", "$CustomWidth",
  "+set", "r_height", "$CustomHeight",
  "+set", "s_initsound", $soundInit,
  "+set", "s_useOpenAL", $useOpenAL
)

if (($CustomWidth -gt 0) -and ($CustomHeight -gt 0)) {
  $clientArgs += @(
    "+set", "r_mode", "-1"
  )
}

$clientArgs += @("+map", $Map)

$requiredPatterns = switch ($Module) {
  "renderer" {
    @(
      "Trying to load ""renderer_opengl1_x86_64\.dll""",
      "SDL using driver """,
      "GL_VENDOR:",
      "GL_RENDERER:",
      "GL_VERSION:",
      "----- finished R_Init -----"
    )
  }
  "renderer-opengl2" {
    @(
      "Trying to load ""renderer_opengl2_x86_64\.dll""",
      "SDL using driver """,
      "GL_VENDOR:",
      "GL_RENDERER:",
      "GL_VERSION:",
      "----- finished R_Init -----"
    )
  }
  "filesystem-network" {
    @(
      "We are looking in the current search path:",
      "data-1\.1\.0\.pk3",
      "map-$([Regex]::Escape($Map))-1\.1\.0\.pk3",
      "Winsock Initialized",
      "Opening IP socket:",
      "Loading DLL file: .*gamex86_64\.dll",
      "Server: $([Regex]::Escape($Map))"
    )
  }
  "audio" {
    @(
      "------ Initializing Sound ------",
      "SDL_Init\( SDL_INIT_AUDIO \)\.\.\. OK",
      "Format:\s+AUDIO_(U8|S16LSB|S16MSB)",
      "SDL audio initialized\.",
      "Sound initialization successful\.",
      "Sound memory manager started"
    )
  }
  "audio-openal" {
    @(
      "------ Initializing Sound ------",
      "OpenAL info:",
      "Renderer:\s+OpenAL Soft",
      "Sound initialization successful\."
    )
  }
}

$readyPattern = switch ($Module) {
  "renderer" { "----- finished R_Init -----" }
  "renderer-opengl2" { "----- finished R_Init -----" }
  "filesystem-network" { "Opening IP socket:" }
  "audio" { "Sound memory manager started" }
  "audio-openal" { "Sound initialization successful\." }
}

$forbiddenPatterns = @(
  "Loading vm file vm/ui\.qvm",
  "Loading vm file vm/cgame\.qvm",
  "Loading vm file vm/game\.qvm",
  "Client fatal crashed:",
  "Server fatal crashed:",
  "Server crashed:",
  "recursive error after:",
  "Sys_Error:"
)

if ($Module -eq "audio-openal") {
  $forbiddenPatterns += 'Failed to load library: "OpenAL32\.dll"'
}

$process = Start-Process -FilePath $clientExe -ArgumentList $clientArgs -WorkingDirectory $launchWorkingDirectory -PassThru

$startupDeadline = (Get-Date).AddSeconds($StartupTimeoutSeconds)
$logText = ""
$ready = $false

try {
  while ((Get-Date) -lt $startupDeadline) {
    if ($process.HasExited) {
      break
    }

    if (Test-Path -LiteralPath $logPath) {
      $logText = Get-Content -LiteralPath $logPath -Raw
      if ($logText -match $readyPattern) {
        $ready = $true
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
  throw "Module smoke test '$Module' did not produce '$logPath'."
}

$logText = Get-Content -LiteralPath $logPath -Raw

if (-not $ready -and $logText -notmatch $readyPattern) {
  throw "Module smoke test '$Module' never reached its ready marker '$readyPattern'. See '$logPath'."
}

foreach ($pattern in $requiredPatterns) {
  if ($logText -notmatch $pattern) {
    throw "Module smoke test '$Module' is missing expected log pattern '$pattern'. See '$logPath'."
  }
}

if (($CustomWidth -gt 0) -and ($CustomHeight -gt 0) -and [string]::IsNullOrWhiteSpace($ModeRegex)) {
  $modeDescriptor = if ($Fullscreen -eq 0) { "windowed" } else { "fullscreen" }
  $modePattern = "MODE: -1, $CustomWidth x $CustomHeight $modeDescriptor"
  if ($logText -notmatch [Regex]::Escape($modePattern)) {
    throw "Module smoke test '$Module' is missing expected mode marker '$modePattern'. See '$logPath'."
  }
}

if (-not [string]::IsNullOrWhiteSpace($ModeRegex)) {
  if ($logText -notmatch $ModeRegex) {
    throw "Module smoke test '$Module' is missing expected mode regex '$ModeRegex'. See '$logPath'."
  }
}

foreach ($pattern in $forbiddenPatterns) {
  if ($logText -match $pattern) {
    throw "Module smoke test '$Module' hit forbidden log pattern '$pattern'. See '$logPath'."
  }
}
