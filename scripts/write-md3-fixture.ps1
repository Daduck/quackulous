# Two frames and a tag in a single maximum-size MD3 grid. Coordinates, UVs
# and triangles reference vertices on both sides of each tessellation break.
function Write-Md3Fixture {
  param([Parameter(Mandatory = $true)][string]$Path)

  $stream = [IO.MemoryStream]::new()
  $writer = [IO.BinaryWriter]::new($stream)
  function Write-Field([string]$Text, [int]$Size) {
    $writer.Write([Text.Encoding]::ASCII.GetBytes($Text.PadRight($Size, [char]0)))
  }

  try {
    $side = 64
    $vertices = $side * $side
    $triangles = ($side - 1) * ($side - 1) * 2
    $surface = 108 + 2 * 56 + 2 * 112
    $faces = 108 + 68
    $uv = $faces + 12 * $triangles
    $xyz = $uv + 8 * $vertices
    $size = $xyz + 16 * $vertices
    Write-Field 'IDP3' 4
    $writer.Write(15)
    Write-Field 'grid' 64
    foreach ($n in @(0, 2, 1, 1, 0, 108, 220, $surface, ($surface + $size))) {
      $writer.Write([int]$n)
    }
    foreach ($f in 0, 1) {
      foreach ($n in @(0, -32, -32, 2, 32, 32, 0, 0, 0, 48)) { $writer.Write([single]$n) }
      Write-Field "frame$f" 16
    }
    foreach ($f in 0, 1) {
      Write-Field 'tag_back' 64
      foreach ($n in @(2, 3, (6 + 4 * $f), 1, 0, 0, 0, 1, 0, 0, 0, 1)) { $writer.Write([single]$n) }
    }
    Write-Field 'IDP3' 4
    Write-Field 'grid' 64
    foreach ($n in @(0, 2, 1, $vertices, $triangles, $faces, 108, $uv, $xyz, $size)) {
      $writer.Write([int]$n)
    }
    Write-Field '*white' 64
    $writer.Write(0)
    for ($y = 0; $y -lt $side - 1; $y++) {
      for ($x = 0; $x -lt $side - 1; $x++) {
        $v = $x + $y * $side
        foreach ($n in @($v, ($v+1), ($v+$side), ($v+1), ($v+$side+1), ($v+$side))) {
          $writer.Write([int]$n)
        }
      }
    }
    for ($v = 0; $v -lt $vertices; $v++) {
      $writer.Write([single](($v % $side) / 63))
      $writer.Write([single](($v -shr 6) / 63))
    }
    foreach ($f in 0, 1) {
      for ($v = 0; $v -lt $vertices; $v++) {
        $writer.Write([int16](128 * $f))
        $writer.Write([int16](64 * (($v % $side) - 32)))
        $writer.Write([int16](64 * (($v -shr 6) - 32)))
        $writer.Write([int16]64)
      }
    }
    if ($stream.Length -ne $surface + $size) { throw 'Incorrect MD3 fixture size' }
    [IO.File]::WriteAllBytes($Path, $stream.ToArray())
  } finally { $writer.Dispose() }
}
