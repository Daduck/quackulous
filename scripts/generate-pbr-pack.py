"""Generate calibrated PBR normal (_n.png) and ORM (_orm.png) maps for Quackulous.

Outputs to gamedata/base/z_quackulous-pbr.pk3 using data-1.1.0.pk3 and preferring
higher-resolution diffuse overrides from z_data-1.1.0-hd.pk3 when available.
"""

from __future__ import annotations

import io
import os
import tempfile
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
BASE_PK3 = ROOT / "gamedata" / "base" / "data-1.1.0.pk3"
HD_PK3 = ROOT / "gamedata" / "base" / "z_data-1.1.0-hd.pk3"
OUT_PK3 = ROOT / "gamedata" / "base" / "z_quackulous-pbr.pk3"

TARGET_PREFIXES = (
    "models/weapons/",
    "models/buildables/",
    "models/players/",
    "textures/titan/",
    "textures/tremor/",
)

IMAGE_EXTS = (".tga", ".jpg", ".jpeg", ".png")

SKIP_SUFFIXES = ("_n", "_s", "_h", "_orm", "_glow", "_e")
SKIP_SUBSTRINGS = ("crosshair", "icon", "/ui/", "/gfx/", "flash", "muzzle", "flare", "spark")


def classify_material(stem_lower: str) -> tuple[float, float, float, float]:
    """Return (metallic, rough_min, rough_max, normal_strength)."""
    alien_keys = (
        "alien", "level0", "level1", "level2", "level3", "level4",
        "overmind", "egg", "acid", "hive", "barricade", "booster",
        "trapper", "creep", "abuild", "hovel", "bsuit_a", "flesh",
    )
    metal_keys = (
        "weapons/", "human", "armoury", "reactor", "mgturret", "tesla",
        "repeater", "medistat", "telenode", "dcc", "metal", "steel",
        "grate", "vent", "pipe", "support", "tech", "door", "trim",
        "panel", "armor", "armour", "chrome", "iron", "dent", "runner",
        "ship", "hull", "beam", "girder", "plate", "boiler", "box",
    )
    matte_keys = (
        "rock", "dirt", "stone", "concrete", "brick", "sand", "plaster",
        "wood", "asteroid", "moss", "mud", "gravel",
    )

    if any(k in stem_lower for k in alien_keys):
        return (0.0, 0.22, 0.44, 2.2)
    if any(k in stem_lower for k in matte_keys):
        return (0.0, 0.72, 0.94, 1.8)
    if any(k in stem_lower for k in metal_keys):
        return (0.72, 0.25, 0.54, 2.4)
    # Neutral structural surface fallback
    return (0.15, 0.48, 0.78, 1.9)


def generate_normal_height(lum: np.ndarray, strength: float) -> Image.Image:
    # Smooth height slightly to reduce JPEG block noise
    h_img = Image.fromarray(np.clip(lum * 255.0, 0, 255).astype(np.uint8), mode="L")
    h_smooth = np.asarray(h_img.filter(ImageFilter.GaussianBlur(radius=0.8)), dtype=np.float32) / 255.0

    # Wrap-friendly Sobel gradients
    tl = np.roll(np.roll(h_smooth, 1, axis=0), 1, axis=1)
    t  = np.roll(h_smooth, 1, axis=0)
    tr = np.roll(np.roll(h_smooth, 1, axis=0), -1, axis=1)
    l  = np.roll(h_smooth, 1, axis=1)
    r  = np.roll(h_smooth, -1, axis=1)
    bl = np.roll(np.roll(h_smooth, -1, axis=0), 1, axis=1)
    b  = np.roll(h_smooth, -1, axis=0)
    br = np.roll(np.roll(h_smooth, -1, axis=0), -1, axis=1)

    dx = ((tr + 2.0 * r + br) - (tl + 2.0 * l + bl)) * strength
    dy = ((bl + 2.0 * b + br) - (tl + 2.0 * t + tr)) * strength
    dz = np.ones_like(dx)

    inv_len = 1.0 / np.sqrt(dx * dx + dy * dy + dz * dz + 1e-8)
    nx = (-dx * inv_len * 0.5 + 0.5) * 255.0
    ny = (-dy * inv_len * 0.5 + 0.5) * 255.0
    nz = (dz * inv_len * 0.5 + 0.5) * 255.0
    ha = h_smooth * 255.0

    rgba = np.stack([nx, ny, nz, ha], axis=-1).clip(0, 255).astype(np.uint8)
    return Image.fromarray(rgba, mode="RGBA")


def generate_orm(
    lum: np.ndarray,
    sat: np.ndarray,
    metallic_base: float,
    r_min: float,
    r_max: float,
) -> Image.Image:
    # Cavity AO from local luminance contrast
    l_img = Image.fromarray(np.clip(lum * 255.0, 0, 255).astype(np.uint8), mode="L")
    l_blur = np.asarray(l_img.filter(ImageFilter.GaussianBlur(radius=3.0)), dtype=np.float32) / 255.0
    cavity = np.clip(0.88 + (lum - l_blur) * 1.4, 0.45, 1.0)
    ao = cavity * 255.0

    # Higher luminance micro-detail tends to be smoother/polished; darker creases rougher
    rough = r_max - (r_max - r_min) * np.clip(lum * 0.85 + 0.15, 0.0, 1.0)
    rough = np.clip(rough, 0.04, 1.0) * 255.0

    # Strongly saturated painted decals / rust / colored stripes stay less metallic
    metal_mask = np.clip(1.0 - np.maximum(sat - 0.25, 0.0) * 1.6, 0.1, 1.0)
    metal = np.clip(metallic_base * metal_mask, 0.0, 1.0) * 255.0

    rgb = np.stack([ao, rough, metal], axis=-1).clip(0, 255).astype(np.uint8)
    return Image.fromarray(rgb, mode="RGB")


def should_process(path: str) -> bool:
    low = path.lower()
    if not low.startswith(TARGET_PREFIXES):
        return False
    if not low.endswith(IMAGE_EXTS):
        return False
    stem = low.rsplit(".", 1)[0]
    if any(stem.endswith(s) for s in SKIP_SUFFIXES):
        return False
    if any(s in low for s in SKIP_SUBSTRINGS):
        return False
    if "/light_" in low or stem.endswith("light"):
        return False
    return True


def main() -> None:
    if not BASE_PK3.exists():
        raise FileNotFoundError(f"Missing base archive: {BASE_PK3}")

    sources: dict[str, tuple[str, str]] = {}  # stem_lower -> (pk3_label, member_name)
    with zipfile.ZipFile(BASE_PK3, "r") as base:
        for n in base.namelist():
            if should_process(n):
                stem_l = n.rsplit(".", 1)[0].lower()
                sources[stem_l] = ("base", n)

    if HD_PK3.exists():
        with zipfile.ZipFile(HD_PK3, "r") as hd:
            for n in hd.namelist():
                if should_process(n):
                    stem_l = n.rsplit(".", 1)[0].lower()
                    sources[stem_l] = ("hd", n)

    print(f"Found {len(sources)} target textures for PBR generation.")

    fd, tmp_name = tempfile.mkstemp(prefix="z_pbr_", suffix=".pk3", dir=OUT_PK3.parent)
    os.close(fd)
    count = 0
    try:
        with (
            zipfile.ZipFile(BASE_PK3, "r") as base,
            zipfile.ZipFile(HD_PK3, "r") if HD_PK3.exists() else open(os.devnull, "rb") as hd_or_null,
            zipfile.ZipFile(tmp_name, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as out,
        ):
            hd = hd_or_null if HD_PK3.exists() else None
            for stem_l in sorted(sources):
                src_label, member = sources[stem_l]
                raw = (hd if (src_label == "hd" and hd is not None) else base).read(member)
                try:
                    im = Image.open(io.BytesIO(raw)).convert("RGB")
                except Exception as exc:
                    print(f"  SKIP {member}: {exc}")
                    continue

                # Cap huge maps at 512 for fast load & modest VRAM during P2 baseline
                w, h = im.size
                if max(w, h) > 512:
                    scale = 512.0 / float(max(w, h))
                    nw = max(4, int(round(w * scale / 4)) * 4)
                    nh = max(4, int(round(h * scale / 4)) * 4)
                    im = im.resize((nw, nh), Image.Resampling.LANCZOS)

                arr = np.asarray(im, dtype=np.float32) / 255.0
                lum = 0.2126 * arr[..., 0] + 0.7152 * arr[..., 1] + 0.0722 * arr[..., 2]
                cmax = arr.max(axis=-1)
                cmin = arr.min(axis=-1)
                sat = np.where(cmax > 1e-4, (cmax - cmin) / np.maximum(cmax, 1e-4), 0.0)

                metallic, r_min, r_max, n_strength = classify_material(stem_l)
                stem = member.rsplit(".", 1)[0]

                n_img = generate_normal_height(lum, n_strength)
                orm_img = generate_orm(lum, sat, metallic, r_min, r_max)

                nbuf = io.BytesIO()
                n_img.save(nbuf, format="PNG")
                out.writestr(f"{stem}_n.png", nbuf.getvalue())

                obuf = io.BytesIO()
                orm_img.save(obuf, format="PNG")
                out.writestr(f"{stem}_orm.png", obuf.getvalue())

                count += 1

        os.replace(tmp_name, OUT_PK3)
    except Exception:
        if os.path.exists(tmp_name):
            os.remove(tmp_name)
        raise

    size_mb = OUT_PK3.stat().st_size / (1024 * 1024)
    print(f"Wrote {OUT_PK3} ({count} material pairs = {count * 2} maps, {size_mb:.1f} MB).")


if __name__ == "__main__":
    main()
