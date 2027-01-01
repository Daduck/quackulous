"""Pack the stock flame3..flame25 sprite sequence using only local game data."""

import argparse
from pathlib import Path
import struct
import tempfile
import zipfile
import zlib


SOURCE = Path(__file__).resolve().parents[1] / "gamedata/base/data-1.1.0.pk3"
COLS, ROWS, CELL = 8, 4, 128
WIDTH, HEIGHT = COLS * CELL, ROWS * CELL
HEADER = struct.pack("<BBB9xHHBB", 0, 0, 2, WIDTH, HEIGHT, 24, 0)
SIZE = len(HEADER) + WIDTH * HEIGHT * 3


def build_atlas(source):
    # Stock TGAs and the output are uncompressed, bottom-up, true-color.
    # Shader flame3 maps to flame02.tga, and flame25 to flame24.tga.
    atlas = bytearray(SIZE)
    atlas[:18] = HEADER
    with zipfile.ZipFile(source) as pak:
        for index in range(23):
            name = f"gfx/flame/flame{index + 2:02}.tga"
            entry = pak.getinfo(name)
            if entry.file_size > 18 + CELL * CELL * 4 + 26:
                raise ValueError(f"oversized frame {name}")
            data = pak.read(entry)
            if len(data) < 18:
                raise ValueError(f"missing header in {name}")
            bits = data[16]
            stride = CELL * (bits // 8)
            expected = struct.pack("<BBB9xHHBB", 0, 0, 2, CELL, CELL, bits, 8 if bits == 32 else 0)
            if bits not in (24, 32) or data[:18] != expected or len(data) < 18 + CELL * stride:
                raise ValueError(f"unsupported or truncated frame {name}")

            row, col = divmod(index, COLS)
            for y in range(CELL):
                start = 18 + y * stride
                line = bytearray(data[start:start + stride])
                if bits == 32:
                    if line[3::4] != b"\xff" * CELL:
                        raise ValueError(f"non-opaque frame {name}")
                    del line[3::4]
                dst = 18 + (((ROWS - 1 - row) * CELL + y) * WIDTH + col * CELL) * 3
                atlas[dst:dst + len(line)] = line
    return atlas


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--output", type=Path, required=True, help="Generated gfx/flame/atlas.tga")
    parser.add_argument("--staged", action="store_true", help="Discard stale build output when source frames are missing")
    args = parser.parse_args()
    target = args.output
    if target.suffix.lower() != ".tga" or target.resolve() == args.source.resolve():
        parser.error("output must be a separate .tga file")

    try:
        atlas = build_atlas(args.source)
    except (OSError, KeyError, ValueError, zipfile.BadZipFile, zlib.error, NotImplementedError) as error:
        # A previous build may have produced a sheet from a different pak.
        if args.staged and target.is_file() and target.stat().st_size == SIZE:
            with target.open("rb") as old:
                generated = old.read(18) == HEADER
            if generated:
                target.unlink()
        print(f"Flame atlas skipped: {error}")
        return

    if not target.is_file() or target.stat().st_size != SIZE or target.read_bytes() != atlas:
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=target.parent) as temp:
            path = Path(temp) / "atlas.tga"
            path.write_bytes(atlas)
            path.replace(target)
    print(f"Flame atlas: 23 frames, {WIDTH}x{HEIGHT}")


if __name__ == "__main__":
    main()
