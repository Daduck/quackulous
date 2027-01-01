[CmdletBinding(DefaultParameterSetName = 'Standard')]
param(
  [Parameter(Mandatory = $true)][string]$RuntimeRoot,
  [ValidateSet('opengl1', 'opengl2')][string]$Renderer = 'opengl2',
  [Parameter(ParameterSetName = 'Wide')][switch]$Ultrawide,
  [Parameter(ParameterSetName = 'UHD')][switch]$UHD
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$runtime = (Resolve-Path -LiteralPath $RuntimeRoot).Path
$homePath = Join-Path $runtime ('testhome\equipment-' + [guid]::NewGuid().ToString('N'))
$base = Join-Path $homePath 'base'
$width = if ($UHD) { 3840 } elseif ($Ultrawide) { 1720 } else { 1280 }
$height = if ($UHD) { 2160 } else { 720 }
$fps = if ($UHD) { 30 } else { 60 }
New-Item -ItemType Directory -Path $base -Force | Out-Null
Write-Host "Equipment screenshots and log in '$base'."

# The isolated menu copies call the same actions as the shipped buttons.
# Engine scripts append commands, so each action queues its own continuation.
$source = Join-Path $runtime 'base/ui'
$ui = Join-Path $base 'ui'
New-Item -ItemType Directory -Path $ui -Force | Out-Null
$armoury = Get-Content -Raw -LiteralPath (Join-Path $source 'tremulous_humanarmoury.menu')
$selector = Get-Content -Raw -LiteralPath (Join-Path $source 'ingame_selector.h')
$evolve = Get-Content -Raw -LiteralPath (Join-Path $source 'tremulous_alienupgrade.menu')
if ($armoury -notmatch 'uiScript SellToArmoury;' -or $armoury -notmatch 'uiScript BuyFromArmoury;' -or
    $selector -notmatch 'uiScript CHOICE_ACTION;' -or $evolve -notmatch 'CHOICE_ACTION UpgradeToNewClass') {
  throw 'Missing menu action in staged UI.'
}
$armoury.Replace('setFocus buylist', 'setFocus buylist; uiScript SellToArmoury; exec "exec sold.cfg"').
  Replace('    onOpen', '    onClose { uiScript BuyFromArmoury; exec "exec bought.cfg" } onOpen') |
  Set-Content -LiteralPath (Join-Path $ui 'tremulous_humanarmoury.menu') -Encoding ASCII
$selector.Replace('setFocus list }', 'setFocus list } onClose { uiScript CHOICE_ACTION; exec "exec evolved.cfg" }') |
  Set-Content -LiteralPath (Join-Path $ui 'evolve-test.h') -Encoding ASCII
$evolve.Replace('ui/ingame_selector.h', 'ui/evolve-test.h') |
  Set-Content -LiteralPath (Join-Path $ui 'tremulous_alienupgrade.menu') -Encoding ASCII

# Sell the rifle, wait more than one second, then buy it back from the
# refreshed list. Only the UI can issue the sell, buy and evolve commands.
@('fixedtime 40', 'wait 15', 'team humans', 'wait 25', 'class rifle', 'wait 110',
  'setviewpos -420 -20 38 0', 'wait 80', 'give funds', 'wait 30', 'closemenus',
  'echo equipment-start', 'ui_carriage', 'menu tremulous_humanarmoury') |
  Set-Content -LiteralPath (Join-Path $base 'equipment.cfg') -Encoding ASCII
@('wait 85', 'echo equipment-sold', 'ui_carriage', 'screenshotJPEG armoury', 'closemenus') |
  Set-Content -LiteralPath (Join-Path $base 'sold.cfg') -Encoding ASCII
@('wait 60', 'echo equipment-bought', 'ui_carriage', 'team aliens', 'wait 40',
  'class level0', 'wait 120', 'give funds', 'wait 40', 'closemenus',
  'echo equipment-alien', 'ui_currentClass', 'menu tremulous_alienupgrade',
  'wait 35', 'screenshotJPEG evolve', 'wait 2', 'closemenus') |
  Set-Content -LiteralPath (Join-Path $base 'bought.cfg') -Encoding ASCII
@('wait 55', 'echo equipment-evolved', 'ui_currentClass', 'quit') |
  Set-Content -LiteralPath (Join-Path $base 'evolved.cfg') -Encoding ASCII
$clientArgs = @(
  '+set', 'fs_basepath', ('"' + $runtime + '"'), '+set', 'fs_homepath', ('"' + $homePath + '"'),
  '+set', 'cl_renderer', $Renderer, '+set', 'logfile', '2',
  '+set', 'com_introplayed', '1', '+set', 's_initsound', '0',
  '+set', 'sv_pure', '0', '+set', 'vm_ui', '0', '+set', 'vm_cgame', '0', '+set', 'vm_game', '0',
  '+set', 'net_ip', '127.0.0.1', '+set', 'net_enabled', '1', '+set', 'net_port', '27989',
  '+set', 'g_bot_count', '0', '+set', 'con_notifytime', '0', '+set', 'cg_drawFPS', '0', '+set', 'r_fullscreen', '0',
  '+set', 'r_width', $width, '+set', 'r_height', $height, '+set', 'r_ext_multisample', '0',
  '+set', 'com_maxfps', $fps, '+set', 'activeAction', '"exec equipment.cfg"', '+devmap', 'tremor'
)
$client = Join-Path $runtime 'tremulous.x86_64.exe'
$process = Start-Process -FilePath $client -WorkingDirectory $runtime -ArgumentList $clientArgs -WindowStyle Hidden -PassThru
try {
  if (!$process.WaitForExit(90000) -or $process.ExitCode -ne 0) {
    throw "Equipment run failed. See '$base'."
  }
} finally {
  if (!$process.HasExited) { Stop-Process -Id $process.Id -Force; $process.WaitForExit() }
}
$log = Get-Content -LiteralPath (Join-Path $base 'qconsole.log') -Raw
if ($log -notmatch "renderer_$($Renderer)_x86_64\.dll" -or
    $log -match 'Loading vm file|ERROR:|GL_INVALID|Sys_Error:') {
  throw "Unexpected renderer or runtime error. See '$base'."
}

# Native server snapshots on stock Tremor. Rifle = W10, Dretch = class 3,
# Basilisk = class 4. Evolution costs one kill (400 internal credit units).
$offset = 0
foreach ($pattern in @(
    'equipment-start\s+"ui_carriage" is:"W10 \$\^7"',
    'equipment-sold\s+"ui_carriage" is:"\$\^7"',
    'Wrote screenshots/armoury.jpg',
    'equipment-bought\s+"ui_carriage" is:"W10 \$\^7"',
    'equipment-alien\s+"ui_currentClass" is:"3 3600\^7"',
    'Wrote screenshots/evolve.jpg',
    'equipment-evolved\s+"ui_currentClass" is:"4 3200\^7"',
    'Client Shutdown \(Client quit\)'
  )) {
  $event = [regex]::new($pattern).Match($log, $offset)
  if (!$event.Success) { throw "Missing or out-of-order '$pattern'. See '$base'." }
  $offset = $event.Index + $event.Length
}
Add-Type -AssemblyName System.Drawing
foreach ($shot in 'armoury', 'evolve') {
  $image = [Drawing.Bitmap]::FromFile((Join-Path $base "screenshots\$shot.jpg"))
  try {
    if ($image.Width -ne $width -or $image.Height -ne $height) {
      throw "Unexpected viewport in $shot.jpg. See '$base'."
    }
  } finally { $image.Dispose() }
}
Write-Host "Rifle sold and repurchased, Dretch evolved to Basilisk at $($width)x$height with $Renderer."
