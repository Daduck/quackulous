"""Prefilter a linear HDR NumPy cube into a Quackulous GL2 RGBA16F DDS.

Input shape (6, size, size, 3 or 4), floating point, +X -X +Y -Y +Z -Z.
Use OpenGL face coordinates (row 0 is t=0). Alpha is ignored. The default
uses GL2 lookup directions, like the engine's cubemap export. Pass --world
for a cube indexed by physical world direction in the same face convention.
Match size to r_cubemapSize (default 128). No gamma or exposure correction.
"""

import argparse
from pathlib import Path
import struct
import tempfile

import numpy as np


# Major axis, increasing column and increasing row in GL cube coordinates.
AXES = np.repeat(np.eye(3, dtype=np.float32), 2, axis=0)
AXES[1::2] *= -1
RIGHT = np.array([(0, 0, -1), (0, 0, 1), (1, 0, 0), (1, 0, 0),
                  (1, 0, 0), (-1, 0, 0)], dtype=np.float32)
DOWN = np.array([(0, -1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1),
                 (0, -1, 0), (0, -1, 0)], dtype=np.float32)


def load_cube(path, world=False):
    cube = np.load(path, allow_pickle=False, mmap_mode="r")
    if not isinstance(cube, np.ndarray):
        cube.close()
        raise ValueError("expected one .npy array")
    if cube.ndim != 4 or cube.shape[0] != 6 or cube.shape[1] != cube.shape[2] or cube.shape[3] not in (3, 4):
        raise ValueError("expected (6, size, size, 3 or 4) faces")
    size = cube.shape[1]
    if size < 2 or size > 2048 or size & (size - 1):
        raise ValueError("size must be a power of two from 2 to 2048")
    if cube.dtype.kind != "f" or not np.isfinite(cube).all():
        raise ValueError("expected finite floating point samples")
    rgb = cube[..., :3]
    if rgb.min() < 0 or rgb.max() > 65504:
        raise ValueError("linear RGB must fit nonnegative RGBA16F [0, 65504]")
    rgb = np.ascontiguousarray(rgb, dtype=np.float32)
    if world:
        # lightall_fp reflects surface-to-eye E. Thus GL +X samples world
        # -X, matching tr_main.c R_RenderCubemapSide. Negate direction.
        converted = np.empty_like(rgb)
        for face in range(6):
            converted[face] = np.flip(rgb[face ^ 1], axis=1 if face in (2, 3) else 0)
        rgb = converted
    return rgb


def project(directions):
    axis = np.abs(directions).argmax(axis=-1)
    major = np.take_along_axis(directions, axis[..., None], axis=-1)[..., 0]
    face = axis * 2 + (major < 0)
    u = np.einsum("...i,...i->...", directions, RIGHT[face]) / np.abs(major)
    v = np.einsum("...i,...i->...", directions, DOWN[face]) / np.abs(major)
    return face, u, v


def padded_cube(cube):
    """Fetch bilinear border taps from the adjacent face, including rotations."""
    size = cube.shape[1]
    padded = np.pad(cube, ((0, 0), (1, 1), (1, 1), (0, 0)))
    pos = np.arange(1, size + 1)
    edge = np.zeros_like(pos)
    # Project the four one-texel strips only, not the whole face.
    x = np.concatenate((pos, pos, edge, edge + size + 1))
    y = np.concatenate((edge, edge + size + 1, pos, pos))
    u = (2 * x - 1) / size - 1
    v = (2 * y - 1) / size - 1
    for f in range(6):
        other, s, t = project(AXES[f] + u[:, None] * RIGHT[f] + v[:, None] * DOWN[f])
        cols = np.clip(((s + 1) * size / 2).astype(int), 0, size - 1)
        rows = np.clip(((t + 1) * size / 2).astype(int), 0, size - 1)
        padded[f, y, x] = cube[other, rows, cols]
    # Three faces meet at each cube corner.
    for a, b in ((0, 1), (-1, -2)):
        for c, d in ((0, 1), (-1, -2)):
            padded[:, a, c] = (padded[:, b, c] + padded[:, a, d] + padded[:, b, d]) / 3
    return padded


def sample(padded, directions):
    face, u, v = project(directions)
    scale = (padded.shape[1] - 2) / 2
    x, y = (u + 1) * scale + 0.5, (v + 1) * scale + 0.5
    col, row = x.astype(int), y.astype(int)
    fx, fy = (x - col)[..., None], (y - row)[..., None]
    top = padded[face, row, col] * (1 - fx) + padded[face, row, col + 1] * fx
    bottom = padded[face, row + 1, col] * (1 - fx) + padded[face, row + 1, col + 1] * fx
    return top * (1 - fy) + bottom * fy


def source_mips(cube):
    """Solid-angle weighted source pyramid for the GGX sample footprints."""
    size = cube.shape[1]
    edge = np.linspace(-1, 1, size + 1, dtype=np.float64)
    u, v = np.meshgrid(edge, edge)
    area = np.arctan2(u * v, np.sqrt(u*u + v*v + 1))
    weight = np.diff(np.diff(area, axis=0), axis=1).astype(np.float32)[None, :, :, None]
    levels = [padded_cube(cube)]
    while size > 1:
        size //= 2
        total = (cube * weight).reshape(6, size, 2, size, 2, 3).sum(axis=(2, 4))
        weight = weight.reshape(1, size, 2, size, 2, 1).sum(axis=(2, 4))
        cube = total / weight
        levels.append(padded_cube(cube))
    return levels


def ggx_samples(roughness, samples, size):
    # Hammersley sequence. With V=N the reflected ray has N.L=2(N.H)^2-1.
    # Restrict the GGX inverse CDF to the visible hemisphere, normalizing
    # its PDF by 1+alpha^2. The shader uses alpha = roughness squared.
    index = np.arange(samples)
    phi = np.zeros(samples)
    for bit in range(samples.bit_length()):
        phi += ((index >> bit) & 1) * (np.pi / (1 << bit))
    alpha2 = roughness ** 4
    xi = (index + 0.5) / (samples * (1 + alpha2))
    nh2 = (1 - xi) / (1 + (alpha2 - 1) * xi)
    nl = 2 * nh2 - 1
    radial = np.sqrt(1 - nl * nl)
    rays = np.column_stack((radial * np.cos(phi), radial * np.sin(phi), nl))
    pdf = (1 + alpha2) * alpha2 / (4 * np.pi * (1 + (alpha2 - 1) * nh2) ** 2)
    texel_area = 4 * np.pi / (6 * size * size)
    lod = 0.5 * np.log2(1 / (samples * pdf * texel_area))
    return rays.astype(np.float32), nl / nl.sum(), np.clip(np.rint(lod), 0, size.bit_length() - 1)


def filter_level(sources, level, samples):
    size = sources[0].shape[1] - 2
    side = size >> level
    roughness = level / (len(sources) - 1)  # lightall_fp: highestMip * roughness
    rays, weights, lod = ggx_samples(roughness, samples, size)
    # The source LOD grows monotonically with the radial sample index.
    bounds = np.searchsorted(lod, np.arange(len(sources) + 1))
    result = np.empty((6, side, side, 3), dtype=np.float32)
    step = max(1, 65536 // samples)
    for f in range(6):
        out = result[f].reshape(-1, 3)
        for first in range(0, len(out), step):
            block = out[first:first + step]
            row, col = np.divmod(np.arange(first, first + len(block)), side)
            u, v = (2*col + 1) / side - 1, (2*row + 1) / side - 1
            n = AXES[f] + u[:, None] * RIGHT[f] + v[:, None] * DOWN[f]
            n /= np.linalg.norm(n, axis=1, keepdims=True)
            # A common tangent frame across all faces avoids face-edge rotations.
            tangent = np.cross([0, 0, 1], n)
            tangent[np.abs(n[:, 2]) == 1] = (1, 0, 0)
            tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
            frame = np.stack((tangent, np.cross(n, tangent), n), axis=1).astype(np.float32)
            block.fill(0)
            for source, start, end in zip(sources, bounds, bounds[1:]):
                if end > start:
                    directions = rays[start:end] @ frame
                    light = sample(source, directions)
                    block += np.einsum("ijk,j->ik", light, weights[start:end])
    return result


def prefilter(source, output, samples=256, world=False):
    if not 16 <= samples <= 8192:
        raise ValueError("samples must be between 16 and 8192")
    if source.resolve() == output.resolve():
        raise ValueError("input and output paths must differ")
    cube = load_cube(source, world)
    size = cube.shape[1]
    sources = source_mips(cube)
    levels = len(sources)
    # DDS_HEADER then DDS_HEADER_DXT10. DXGI_FORMAT_R16G16B16A16_FLOAT,
    # TEXTURE2D, TEXTURECUBE, one cube. GL2 expects face-major mip chains.
    header = [124, 0x2100F, size, size, size * 8, 0, levels] + [0] * 11
    header += [32, 4, 0x30315844, 0, 0, 0, 0, 0, 0x401008, 0xFE00, 0, 0, 0]
    header += [10, 3, 4, 1, 0]
    stride = sum((size >> i) ** 2 for i in range(levels)) * 8
    output.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        path = Path(temp) / "probe.dds"
        with path.open("wb") as stream:
            stream.write(struct.pack("<4s36I", b"DDS ", *header))
            offset = stream.tell()
            for level in range(levels):
                rgb = filter_level(sources, level, samples) if level else cube
                rgba = np.ones((*rgb.shape[1:3], 4), dtype="<f2")
                for face in range(6):
                    rgba[..., :3] = rgb[face]
                    stream.seek(offset + face * stride)
                    stream.write(rgba.tobytes())
                offset += rgba.nbytes
        path.replace(output)
    return size, levels


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--samples", type=int, default=256, help="GGX rays per output texel (16-8192, default 256)")
    parser.add_argument("--world", action="store_true", help="convert world directions to GL2 lookup directions")
    args = parser.parse_args()
    try:
        size, levels = prefilter(args.source, args.output, args.samples, args.world)
    except (OSError, EOFError, ValueError) as error:
        parser.error(str(error))
    print(f"{args.output}: {size}x{size}, 6 faces, {levels} mips, linear RGBA16F, {args.samples} samples")
