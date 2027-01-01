# Small synthetic sidecars for the stock Tremor BSP. Never write into gamedata.
function Write-LightingFixture {
  param([Parameter(Mandatory = $true)][string]$BasePath)

  $scriptDir = Join-Path $BasePath 'scripts'
  New-Item -ItemType Directory -Force -Path $scriptDir | Out-Null
  @'
smoke/spark
{
  ejector
  {
    particle
    {
      shader sync gfx/sprites/poisoncloud
      realLight
      dynamicLight 0 128 - { 1.0 0.0 0.0 }
      radius 0 5.0 -
      alpha 0 0.7 -
      lifeTime 1400
    }
    count 1
    delay 0
    period 100 - 0
  }
}
'@ | Set-Content -Encoding ASCII -LiteralPath (Join-Path $scriptDir 'smoke.particle')

  $mapDir = Join-Path $BasePath 'maps/tremor'
  $probeDir = Join-Path $BasePath 'cubemaps/tremor'
  New-Item -ItemType Directory -Force -Path $mapDir, $probeDir | Out-Null
  Add-Type -AssemblyName System.Drawing
  $bitmap = [Drawing.Bitmap]::new(128, 128)
  try {
    $canvas = [Drawing.Graphics]::FromImage($bitmap)
    try { $canvas.Clear([Drawing.Color]::FromArgb(128, 128, 255)) }
    finally { $canvas.Dispose() }
    foreach ($index in 0..25) {
      $bitmap.Save((Join-Path $mapDir ('dm_{0:D4}.png' -f $index)), [Drawing.Imaging.ImageFormat]::Png)
    }
  } finally { $bitmap.Dispose() }

  @'
{"Cubemaps":[
  {"Name":"full","Position":[0,0,0]},
  {"Name":"truncated","Position":[512,0,0]},
  {"Name":"negative","Position":[0,512,0]},
  {"Name":"infinite","Position":[-512,0,0]},
  {"Name":"nan","Position":[0,-512,0]}
]}
'@ | Set-Content -LiteralPath (Join-Path $probeDir 'env.json') -Encoding ASCII

  # DDS DX10, R16G16B16A16_FLOAT, one cube. Five mips per face from 16x16 to 1x1.
  $stream = [IO.MemoryStream]::new()
  $writer = [IO.BinaryWriter]::new($stream)
  try {
    $header = @(0x20534444, 124, 0x2100F, 16, 16, 128, 0, 5) + (@(0) * 11) +
      @(32, 4, 0x30315844, 0, 0, 0, 0, 0, 0x401008, 0xFE00, 0, 0, 0, 10, 3, 4, 1, 0)
    foreach ($word in $header) { $writer.Write([int]$word) }
    foreach ($face in 0..5) {
      for ($side = 16; $side -gt 0; $side = $side -shr 1) {
        for ($i = 0; $i -lt $side * $side; $i++) {
          # Vary red per face. Keep alpha at 1.
          $writer.Write([uint16](0x2400 + 128 * $face))
          $writer.Write([uint16]0x2400)
          $writer.Write([uint16]0x2400)
          $writer.Write([uint16]0x3C00)
        }
      }
    }
    # Signed zero is valid radiance. Exercise the last 1x1 mip of face -Z.
    $stream.Position = $stream.Length - 8
    $writer.Write([uint16]0x8000)
    [IO.File]::WriteAllBytes((Join-Path $probeDir '000.dds'), $stream.ToArray())
    # One missing half float must reject the entire second probe.
    $stream.SetLength($stream.Length - 2)
    [IO.File]::WriteAllBytes((Join-Path $probeDir '001.dds'), $stream.ToArray())
    # Restore the alpha, then corrupt a different channel in each full DDS.
    $stream.Position = $stream.Length
    $writer.Write([uint16]0x3C00)
    $badSamples = @(0xBC00, 0x7C00, 0x7E00) # -1, +Inf, NaN
    foreach ($channel in 0..2) {
      $stream.Position = $stream.Length - 8 + 2 * $channel
      $writer.Write([uint16]$badSamples[$channel])
      $name = '{0:D3}.dds' -f ($channel + 2)
      [IO.File]::WriteAllBytes((Join-Path $probeDir $name), $stream.ToArray())
      $stream.Position -= 2
      $writer.Write([uint16]0x2400)
    }
  } finally {
    $writer.Dispose()
    $stream.Dispose()
  }
}
