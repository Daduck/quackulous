param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [string]$Map = "tremor",
  [int]$TimeoutSeconds = 45,
  [int]$ShutdownTimeoutSeconds = 15
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$runtimeRootPath = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$launchWorkingDirectory = (Resolve-Path -LiteralPath (Join-Path $runtimeRootPath "..\\..")).Path
$serverExe = Join-Path $runtimeRootPath "tremded.x86_64.exe"
$mapPk3 = Join-Path $runtimeRootPath "base\map-$Map-1.1.0.pk3"
$homeRoot = Join-Path $runtimeRootPath "testhome\bot-progression"
$homeBase = Join-Path $homeRoot "base"
$logPath = Join-Path $homeBase "qconsole.log"
$pidFilePath = Join-Path $homeRoot "tremulous.pid"

if (-not (Test-Path -LiteralPath $serverExe)) {
  throw "Server executable not found at '$serverExe'."
}

if (-not (Test-Path -LiteralPath $mapPk3)) {
  throw "Map pk3 not found at '$mapPk3'."
}

New-Item -ItemType Directory -Path $homeBase -Force | Out-Null

if (Test-Path -LiteralPath $logPath) {
  Remove-Item -LiteralPath $logPath -Force
}

if (Test-Path -LiteralPath $pidFilePath) {
  Remove-Item -LiteralPath $pidFilePath -Force
}

$serverArgs = @(
  "+set", "fs_basepath", $runtimeRootPath,
  "+set", "fs_homepath", $homeRoot,
  "+set", "logfile", "2",
  "+set", "com_abnormalExit", "0",
  "+set", "sv_pure", "0",
  "+set", "vm_game", "0",
  "+set", "net_port", "27962",
  "+set", "g_bot_count", "4",
  "+set", "g_bot_team", "0",
  "+set", "g_freeFundPeriod", "1",
  "+map", $Map
)

$process = Start-Process -FilePath $serverExe -ArgumentList $serverArgs -WorkingDirectory $launchWorkingDirectory -PassThru

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
$logText = ""
$sawProgression = $false

try {
  while ((Get-Date) -lt $deadline) {
    if ($process.HasExited) {
      break
    }

    if (Test-Path -LiteralPath $logPath) {
      $logText = Get-Content -LiteralPath $logPath -Raw
      if (($logText -match "Bot .* evolved to ") -and ($logText -match "Bot .* bought ")) {
        $sawProgression = $true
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
  throw "Bot progression smoke test did not produce '$logPath'."
}

$logText = Get-Content -LiteralPath $logPath -Raw

if (-not $sawProgression) {
  throw "Bot progression smoke test timed out before observing both alien evolution and human armoury purchases. See '$logPath'."
}

$requiredPatterns = @(
  "Loading DLL file: .*gamex86_64\.dll",
  "Server: $([Regex]::Escape($Map))",
  "Bot .* added to team 1",
  "Bot .* added to team 2",
  "Bot .* evolved to ",
  "Bot .* bought "
)

foreach ($pattern in $requiredPatterns) {
  if ($logText -notmatch $pattern) {
    throw "Bot progression smoke test is missing expected log pattern '$pattern'. See '$logPath'."
  }
}

$forbiddenPatterns = @(
  "Server fatal crashed:",
  "Server crashed:",
  "Sys_Error:",
  "recursive error after:"
)

foreach ($pattern in $forbiddenPatterns) {
  if ($logText -match $pattern) {
    throw "Bot progression smoke test hit forbidden log pattern '$pattern'. See '$logPath'."
  }
}
