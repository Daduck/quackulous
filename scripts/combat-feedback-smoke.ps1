param(
  [Parameter(Mandatory = $true)][string]$RuntimeRoot,
  [ValidateSet('opengl1', 'opengl2')][string]$Renderer = 'opengl2',
  [switch]$Ultrawide
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.Drawing
$runtime = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$homePath = Join-Path $runtime ('testhome\feedback-' + [guid]::NewGuid().ToString('N'))
$base = Join-Path $homePath 'base'
$width = if ($Ultrawide) { 1720 } else { 1280 }
New-Item -ItemType Directory -Path $base -Force | Out-Null
Write-Host "Feedback screenshots and log in '$base'."

# With yaw zero, +X is ahead and +Y is left. Wait past the server's
# pain debounce between hits. No reticle, weapon or bots obscure the ring.
$hits = [ordered]@{
  front = '10 0 0'
  right = '0 -10 0'
  rear = '-10 0 0'
  left = '0 10 0'
  diagonal = '10 10 0'
  world = ''
  disabled = '10 0 0'
}
$commands = @('fixedtime 40', 'wait 15', 'team humans', 'wait 25', 'class rifle',
  'wait 110', 'setviewpos -806 -92 38 0', 'wait 80', 'cg_drawGun 0',
  'cg_drawCrosshair 0', 'cg_damageIndicator 1', 'wait 12')
foreach ($hit in $hits.Keys) {
  if ($hit -eq 'disabled') { $commands += 'cg_damageIndicator 0' }
  $commands += @("damage 2 $($hits[$hit])", 'wait 10', "screenshotJPEG $hit")
  if ($hit -eq 'front') {
    # Turn right during the same hit. The old forward direction is now on
    # the left. Wait for the arc to disappear before starting a new hit.
    $commands += @('wait 2', 'setviewpos -806 -92 38 -90', 'wait 10', 'screenshotJPEG turned',
      'wait 30', 'screenshotJPEG expired', 'wait 2', 'setviewpos -806 -92 38 0', 'wait 40')
  } else {
    $commands += 'wait 38'
  }
}
$commands + 'quit' | Set-Content -LiteralPath (Join-Path $base 'feedback.cfg') -Encoding ASCII
$clientArgs = @(
  '+set', 'fs_basepath', ('"' + $runtime + '"'), '+set', 'fs_homepath', ('"' + $homePath + '"'),
  '+set', 'cl_renderer', $Renderer, '+set', 'logfile', '2',
  '+set', 'com_introplayed', '1', '+set', 's_initsound', '0',
  '+set', 'sv_pure', '0', '+set', 'vm_ui', '0', '+set', 'vm_cgame', '0', '+set', 'vm_game', '0',
  '+set', 'net_ip', '127.0.0.1', '+set', 'net_enabled', '1', '+set', 'net_port', '27987',
  '+set', 'g_bot_count', '0', '+set', 'g_debugDamage', '1', '+set', 'r_fullscreen', '0',
  '+set', 'r_width', $width, '+set', 'r_height', '720', '+set', 'r_ext_multisample', '0',
  '+set', 'com_maxfps', '60', '+set', 'activeAction', '"exec feedback.cfg"', '+devmap', 'tremor'
)
$client = Join-Path $runtime 'tremulous.x86_64.exe'
$process = Start-Process -FilePath $client -WorkingDirectory $runtime -ArgumentList $clientArgs -WindowStyle Hidden -PassThru
try {
  if (!$process.WaitForExit(90000) -or $process.ExitCode -ne 0) {
    throw "Combat feedback run failed. See '$base'."
  }
} finally {
  if (!$process.HasExited) { Stop-Process -Id $process.Id -Force; $process.WaitForExit() }
}
$log = Get-Content -LiteralPath (Join-Path $base 'qconsole.log') -Raw
if ($log -notmatch "renderer_${Renderer}_x86_64\.dll" -or
    [regex]::Matches($log, 'client:0 health:\d+ damage:').Count -lt $hits.Count -or
    $log -match 'Loading vm file|ERROR:|GL_INVALID|Sys_Error:') {
  throw "Missing damage events or renderer error. See '$base'."
}

# Measure red coverage and its centroid in the expected annulus. This
# allows for antialiasing and JPEG variation across the two renderers.
$bearings = @{front=0; right=90; rear=180; left=-90; diagonal=-45; turned=-90}
foreach ($hit in (@($hits.Keys) + 'turned' + 'expired')) {
  $image = [Drawing.Bitmap]::FromFile((Join-Path $base "screenshots\$hit.jpg"))
  try {
    if ($image.Width -ne $width -or $image.Height -ne 720) { throw 'Unexpected viewport.' }
    $count = $sumX = $sumY = 0
    for ($y = -52; $y -le 52; $y++) {
      for ($x = -52; $x -le 52; $x++) {
        $r2 = $x*$x + $y*$y
        if ($r2 -lt 41*41 -or $r2 -gt 52*52) { continue }
        $c = $image.GetPixel($width/2 + $x, 360 + $y)
        if ($c.R -gt $c.G + 60 -and $c.R -gt $c.B + 60) {
          $count++
          $sumX += $x
          $sumY += $y
        }
      }
    }
    if ($bearings.ContainsKey($hit)) {
      $angle = [Math]::Atan2($sumX, -$sumY) * 180 / [Math]::PI
      $errorAngle = [Math]::Abs(($angle - $bearings[$hit] + 540) % 360 - 180)
      if ($count -lt 50 -or $errorAngle -gt 12) { throw "$hit gave $count pixels at $angle degrees." }
    } elseif ($count -gt 20) {
      throw "Unexpected damage arc on $hit ($count pixels)."
    }
    Write-Host "$hit passed ($count pixels)."
  } finally { $image.Dispose() }
}
