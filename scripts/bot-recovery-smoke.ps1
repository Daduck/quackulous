param(
  [Parameter(Mandatory = $true)]
  [string]$RuntimeRoot,
  [switch]$HumanTimeout,
  [ValidateRange(1, 600)]
  [int]$TimeoutSeconds = 90
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$runtime = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$client = Join-Path $runtime 'tremulous.x86_64.exe'
foreach ($file in @($client, (Join-Path $runtime 'base\gamex86_64.dll'),
    (Join-Path $runtime 'base\map-tremor-1.1.0.pk3'))) {
  if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
    throw "Recovery smoke requires '$file'."
  }
}

$profilePath = Join-Path $runtime ("testhome\recovery-" + [guid]::NewGuid().ToString('N'))
$base = Join-Path $profilePath 'base'
New-Item -ItemType Directory -Path $base -Force | Out-Null
Write-Host "Recovery smoke logs in '$base'."

# Use destroy with an actual building tool so the core goes through
# the normal delayed blast. Each fixed frame consumes two wait counts.
$commands = if ($HumanTimeout) {
  # Verify expiry of the 32 s protection window with no replacement.
  @(
    'fixedtime 40', 'wait 15', 'team humans', 'wait 25', 'class ckit', 'wait 425',
    'setviewpos -834 -92 38 180', 'wait 25', 'say_team bots attack',
    'addbot Guard humans', 'wait 35', 'destroy', 'wait 1500',
    'echo timeout-before', 'wait 250', 'echo timeout-after',
    'echo recovery-finished', 'quit'
  )
} else {
  # Let the first egg cooldown expire so both builders can be active.
  @(
    'fixedtime 40', 'wait 15', 'team aliens', 'wait 25', 'class builder', 'wait 425',
    'setviewpos 2314 73 0 180', 'wait 25', 'say_team bots attack',
    'addbot Guard aliens', 'wait 35', 'destroy', 'wait 90',
    'addbot Granger aliens builder', 'addbot Mason aliens builder',
    'wait 1100', 'echo recovery-finished', 'quit'
  )
}
$commands | Set-Content -LiteralPath (Join-Path $base 'recovery.cfg') -Encoding ASCII

$clientArgs = @(
  '+set', 'fs_basepath', ('"' + $runtime + '"'), '+set', 'fs_homepath', ('"' + $profilePath + '"'),
  '+set', 'cl_renderer', 'opengl1', '+set', 'logfile', '2',
  '+set', 'com_abnormalExit', '0', '+set', 'com_introplayed', '1',
  '+set', 's_initsound', '0', '+set', 'sv_pure', '0',
  '+set', 'vm_ui', '0', '+set', 'vm_cgame', '0', '+set', 'vm_game', '0',
  '+set', 'g_logFile', 'games.log', '+set', 'g_logFileSync', '1',
  '+set', 'g_debugBots', '1', '+set', 'g_bot_count', '0',
  '+set', 'net_ip', '127.0.0.1', '+set', 'net_enabled', '1', '+set', 'net_port', '27986',
  '+set', 'com_maxfps', '125', '+set', 'r_fullscreen', '0', '+set', 'r_width', '800', '+set', 'r_height', '600',
  '+set', 'activeAction', '"exec recovery.cfg"', '+devmap', 'tremor'
)
$workingDir = (Resolve-Path -LiteralPath (Join-Path $runtime '..\..')).Path
$process = Start-Process -FilePath $client -WorkingDirectory $workingDir -ArgumentList $clientArgs -WindowStyle Hidden -PassThru
try {
  if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
    throw "Recovery smoke timed out after $TimeoutSeconds seconds. See '$base'."
  }
  if ($process.ExitCode -ne 0) {
    throw "Client exited with code $($process.ExitCode). See '$base'."
  }
}
finally {
  if (-not $process.HasExited) {
    Stop-Process -Id $process.Id -Force
    $process.WaitForExit()
  }
}

$console = Get-Content -LiteralPath (Join-Path $base 'qconsole.log') -Raw
$game = Get-Content -LiteralPath (Join-Path $base 'games.log') -Raw
if ($HumanTimeout) {
  if ($game -notmatch 'Deconstruct: 0 \d+ reactor MOD_SUICIDE: .*destroyed by ' -or
      $game -match '\bConstruct: \d+ \d+ reactor\b') {
    throw "Expected a destroyed Reactor with no replacement. See '$base'."
  }
  $patterns = @(
    'BotOrder: team=humans order=attack',
    'BotStrategy: team=humans mode=attack reason=order',
    'BotStrategy: team=humans mode=defend reason=missing',
    'BotGuard: Guard team=humans objective=telenode distance=(?:9[6-9]|1\d\d|2[01]\d)\b',
    'timeout-before', 'BotStrategy: team=humans mode=attack reason=auto', 'timeout-after',
    'recovery-finished', 'Client Shutdown \(Client quit\)'
  )
} else {
  $destroy = [regex]::Match($game, 'Deconstruct: 0 (\d+) overmind MOD_SUICIDE: .*destroyed by ')
  $builds = [regex]::Matches($game, 'Construct: \d+ (\d+) overmind\b')
  if (-not $destroy.Success -or $builds.Count -ne 1 -or $builds[0].Index -lt $destroy.Index -or
      $game -notmatch 'Construct: \d+ \d+ overmind: (Granger|Mason) is building ') {
    throw "Expected one Overmind built by a bot after the player's destroy command. See '$base'."
  }
  $entity = $builds[0].Groups[1].Value
  $builderName = $Matches[1]
  if ($destroy.Groups[1].Value -eq $entity) {
    throw "Expected the original corpse to still occupy its entity slot. See '$base'."
  }

  foreach ($builder in 'Granger', 'Mason') {
    if ($console -notmatch "Bot $builder added to team 1\b") {
      throw "Missing alien builder $builder. See '$base'."
    }
  }

  # Require the same attack order to resume after the guard actually held
  # a safe position beside an egg and the new entity became the active core.
  $patterns = @(
    'BotOrder: team=aliens order=attack',
    'BotStrategy: team=aliens mode=attack reason=order',
    'BotStrategy: team=aliens mode=defend reason=missing',
    'BotGuard: Guard team=aliens objective=eggpod distance=(?:9[6-9]|1\d\d|2[01]\d)\b',
    "BotRebuild: $builderName objective=overmind activeBuilders=2\b",
    "BotCore: team=aliens restored=overmind entity=$entity after=(\d+)ms",
    'BotStrategy: team=aliens mode=attack reason=order',
    'recovery-finished', 'Client Shutdown \(Client quit\)'
  )
}
$offset = 0
foreach ($pattern in $patterns) {
  $event = [regex]::new($pattern).Match($console, $offset)
  if (-not $event.Success) {
    throw "Missing or out-of-order '$pattern'. See '$base'."
  }
  if ($pattern.StartsWith('BotCore:')) {
    # Blast after 5 s, then EF_DEAD after another 500 ms. The corpse
    # remains allocated until 15 s, which must not delay the cache refresh.
    $elapsed = [int]$event.Groups[1].Value
    if ($elapsed -lt 5000 -or $elapsed -ge 15000) {
      throw "Unexpected core recovery delay of $elapsed ms. See '$base'."
    }
  }
  $offset = $event.Index + $event.Length
}
if ($HumanTimeout) {
  Write-Host "Human spawn defended. Automatic attack resumed without a replacement Reactor."
} else {
  Write-Host "Alien spawn defended, two builders active, Overmind $entity restored by $builderName after $elapsed ms and attack resumed."
}
