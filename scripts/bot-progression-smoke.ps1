param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [string]$Map = "tremor",
  [switch]$Builders,
  [switch]$Strategy,
  [int]$TimeoutSeconds = 45,
  [int]$ShutdownTimeoutSeconds = 15
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$runtimeRootPath = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$launchWorkingDirectory = (Resolve-Path -LiteralPath (Join-Path $runtimeRootPath "..\\..")).Path
$serverExe = Join-Path $runtimeRootPath "tremded.x86_64.exe"
$mapPk3 = Join-Path $runtimeRootPath "base\map-$Map-1.1.0.pk3"
$scenario = if ($Strategy) { "bot-strategy" } elseif ($Builders) { "bot-builders" } else { "bot-progression" }
$homeRoot = Join-Path $runtimeRootPath "testhome\$scenario"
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
  "+set", "net_ip", "127.0.0.1",
  "+set", "net_enabled", "1"
)

if ($Strategy) {
  $serverArgs += @(
    "+set", "net_port", "27964",
    "+set", "g_bot_count", "2",
    "+set", "g_bot_team", "0",
    "+set", "g_debugBots", "1",
    "+map", $Map,
    "+say_team", "humans", "bots", "defend",
    "+say_team", "humans", "bots", "attack",
    "+say_team", "aliens", "bots", "attack"
  )
  $teamPatterns = @("BotOrder: team=humans order=defend", "BotOrder: team=aliens order=attack")
  $alien = "BotStrategy: team=aliens mode=attack reason=order"
  $human = "BotStrategy: team=humans mode=defend reason=order"
} elseif ($Builders) {
  $serverArgs += @(
    "+set", "net_port", "27963",
    "+set", "g_bot_count", "0",
    "+set", "sv_maxclients", "2",
    "+set", "sv_timeout", "1",
    "+map", $Map,
    "+addbot", "123", "humans",
    "+addbot", "Temp", "humans",
    "+removebot", "Temp",
    "+addbot", "Granger", "aliens", "builder",
    "+addbot", "Engineer", "humans", "builder"
  )
  # Only the normal game build path writes Construct, after linking the entity.
  $teamPatterns = @("Choose another bot name", "Removed bot Temp", "Bot Granger added to team 1", "Bot Engineer added to team 2")
  $alien = 'Construct: \d+ \d+ (eggpod|overmind|acid_tube|barricade|booster): Granger\^7 is building '
  $human = 'Construct: \d+ \d+ (telenode|reactor|arm|mgturret|repeater|medistat): Engineer\^7 is building '
} else {
  $serverArgs += @(
    "+set", "net_port", "27962",
    "+set", "g_bot_count", "4",
    "+set", "g_bot_team", "0",
    "+set", "g_freeFundPeriod", "1",
    "+map", $Map
  )
  $teamPatterns = @("Bot .* added to team 1", "Bot .* added to team 2")
  $alien = "Bot .* evolved to "
  $human = "Bot .* bought "
}

$process = Start-Process -FilePath $serverExe -ArgumentList $serverArgs -WorkingDirectory $launchWorkingDirectory -WindowStyle Hidden -PassThru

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
      # Leave the two occupied slots running past the forced one-second timeout.
      if (($logText -match $alien) -and ($logText -match $human) -and
          (!$Builders -or ((Get-Date) - $process.StartTime).TotalSeconds -ge 5)) {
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
  throw "$scenario smoke test did not produce '$logPath'."
}

$logText = Get-Content -LiteralPath $logPath -Raw

if (-not $sawProgression) {
  throw "$scenario smoke test timed out waiting for '$alien' and '$human'. See '$logPath'."
}

$requiredPatterns = @(
  "Loading DLL file: .*gamex86_64\.dll",
  "Server: $([Regex]::Escape($Map))",
  $alien,
  $human
) + $teamPatterns

foreach ($pattern in $requiredPatterns) {
  if ($logText -notmatch $pattern) {
    throw "$scenario smoke test is missing expected log pattern '$pattern'. See '$logPath'."
  }
}

$forbiddenPatterns = @(
  "Loading vm file vm/game\.qvm",
  "Bot 123 added",
  "bad address type",
  "Server command overflow",
  "timed out",
  "server is full",
  "Server fatal crashed:",
  "Server crashed:",
  "Sys_Error:",
  "recursive error after:"
)

if ($Strategy) {
  # The second order for humans is inside their cooldown. Aliens stay independent.
  $forbiddenPatterns += "BotOrder: team=humans order=attack"
}

foreach ($pattern in $forbiddenPatterns) {
  if ($logText -match $pattern) {
    throw "$scenario smoke test hit forbidden log pattern '$pattern'. See '$logPath'."
  }
}
