# Dot-source from the GL2 smoke test. Layout follows src/renderercommon/iqm.h.
function Write-IqmFixture {
  param([Parameter(Mandatory = $true)][string]$Path)

  $columns = 100
  $rows = 80
  $vertices = $columns * $rows
  $triangles = 2 * ($columns - 1) * ($rows - 1)
  $stream = [IO.MemoryStream]::new()
  $writer = [IO.BinaryWriter]::new($stream)
  try {
    # Reserve the v2 header. Write offsets after all sections are in place.
    $stream.Position = 124
    $text = "`0grid`0*white`0root`0tag_back`0lift`0"
    $writer.Write([Text.Encoding]::ASCII.GetBytes($text))
    while ($stream.Position % 4) { $writer.Write([byte]0) }
    $mesh = $stream.Position
    foreach ($value in @($text.IndexOf('grid'), $text.IndexOf('*white'), 0, $vertices, 0, $triangles)) {
      $writer.Write([int]$value)
    }

    # Reserve seven iqmVertexArray_t descriptors, then emit planar arrays.
    $arrays = $stream.Position
    $stream.Position += 7 * 20
    $positions = $stream.Position
    for ($y = 0; $y -lt $rows; $y++) {
      for ($x = 0; $x -lt $columns; $x++) {
        $writer.Write([single]0)
        $writer.Write([single]($x - 49.5))
        $writer.Write([single]($y - 39.5))
      }
    }
    $uv = $stream.Position
    for ($y = 0; $y -lt $rows; $y++) {
      for ($x = 0; $x -lt $columns; $x++) {
        $writer.Write([single]($x / ($columns - 1)))
        $writer.Write([single]($y / ($rows - 1)))
      }
    }
    $normals = $stream.Position
    for ($i = 0; $i -lt $vertices; $i++) {
      $writer.Write([single]1)
      $writer.Write([single]0)
      $writer.Write([single]0)
    }
    $tangents = $stream.Position
    for ($i = 0; $i -lt $vertices; $i++) {
      $writer.Write([single]0)
      $writer.Write([single]1)
      $writer.Write([single]0)
      $writer.Write([single]1)
    }

    # Skin from root at the bottom to tag_back at the top. Put the largest
    # weight first so even readers that stop at the first zero see both ends.
    $indices = $stream.Position
    for ($y = 0; $y -lt $rows; $y++) {
      $bones = if ($y -lt $rows / 2) { 0, 1, 0, 0 } else { 1, 0, 0, 0 }
      for ($x = 0; $x -lt $columns; $x++) { $writer.Write([byte[]]$bones) }
    }
    $weights = $stream.Position
    for ($y = 0; $y -lt $rows; $y++) {
      $minor = [byte](255 * [Math]::Min($y, ($rows - 1 - $y)) / ($rows - 1))
      $blend = [byte[]]@((255 - $minor), $minor, 0, 0)
      for ($x = 0; $x -lt $columns; $x++) { $writer.Write($blend) }
    }
    $colors = $stream.Position
    for ($i = 0; $i -lt $vertices; $i++) { $writer.Write([uint32]::MaxValue) }

    $faces = $stream.Position
    for ($y = 0; $y -lt $rows - 1; $y++) {
      for ($x = 0; $x -lt $columns - 1; $x++) {
        $a = $y * $columns + $x
        $b = $a + $columns
        foreach ($index in @($a, $b, ($a + 1), ($a + 1), $b, ($b + 1))) {
          $writer.Write([int]$index)
        }
      }
    }

    # Local translation, identity quaternion, unit scale for each joint.
    $root = 0, 0, 0, 0, 0, 0, 1, 1, 1, 1
    $tag = 2, 4, 6, 0, 0, 0, 1, 1, 1, 1
    $joints = $stream.Position
    $writer.Write($text.IndexOf('root'))
    $writer.Write(-1)
    foreach ($value in $root) { $writer.Write([single]$value) }
    $writer.Write($text.IndexOf('tag_back'))
    $writer.Write(0)
    foreach ($value in $tag) { $writer.Write([single]$value) }

    $poses = $stream.Position
    $writer.Write(-1)
    $writer.Write(97) # root X, quaternion Z and W
    foreach ($value in ($root + @(1, 0, 0, 0, 0, 0.8660254, -1.5, 0, 0, 0))) { $writer.Write([single]$value) }
    $writer.Write(0)
    $writer.Write(4) # tag_back Z
    foreach ($value in ($tag + @(0, 0, 1, 0, 0, 0, 0, 0, 0, 0))) { $writer.Write([single]$value) }

    $animation = $stream.Position
    $writer.Write($text.IndexOf('lift'))
    $writer.Write(0)
    $writer.Write(2)
    $writer.Write([single]10)
    $writer.Write(1) # IQM_LOOP
    $frames = $stream.Position
    # The second quaternion encodes +240 degrees. The short arc turns -120.
    # At halfway the child should follow a -60 degree turn around its parent.
    foreach ($value in @(0, 0, 0, 0, 2, 1, 1, 8)) { $writer.Write([uint16]$value) }
    $bounds = $stream.Position
    foreach ($value in @(0, -49.5, -39.5, 0, 49.5, 39.5, 50, 64,
                         -41, -25, -39.5, 45, 25, 47.5, 52, 71)) {
      $writer.Write([single]$value)
    }

    $stream.Position = $arrays
    # type, flags, format (7 = float, 1 = unsigned byte), size, offset
    foreach ($value in @(0, 0, 7, 3, $positions, 1, 0, 7, 2, $uv, 2, 0, 7, 3, $normals,
                         3, 0, 7, 4, $tangents, 4, 0, 1, 4, $indices, 5, 0, 1, 4, $weights,
                         6, 0, 1, 4, $colors)) {
      $writer.Write([int]$value)
    }
    $stream.Position = 0
    $writer.Write([Text.Encoding]::ASCII.GetBytes("INTERQUAKEMODEL`0"))
    foreach ($value in @(2, $stream.Length, 0, $text.Length, 124, 1, $mesh, 7, $vertices, $arrays,
                         $triangles, $faces, 0, 2, $joints, 2, $poses, 1, $animation, 2, 4, $frames,
                         $bounds, 0, 0, 0, 0)) {
      $writer.Write([int]$value)
    }
    $file = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    [IO.File]::WriteAllBytes($file, $stream.ToArray())
  } finally {
    $writer.Dispose()
  }
}
