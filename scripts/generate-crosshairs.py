"""Generate crisp 256x256 anti-aliased RGBA PNG crosshairs in assets/gfx/2d/."""

from __future__ import annotations

from math import cos, radians, sin
from pathlib import Path
from PIL import Image, ImageDraw

OUT_DIR = Path(__file__).resolve().parent.parent / "assets" / "gfx" / "2d"
SIZE = 512  # draw at 2x and downsample for ultra-crisp anti-aliasing
FINAL = 256
C = SIZE // 2


def new_canvas() -> tuple[Image.Image, ImageDraw.ImageDraw]:
    im = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im)


def save_crosshair(im: Image.Image, name: str) -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    out = im.resize((FINAL, FINAL), Image.Resampling.LANCZOS)
    out.save(OUT_DIR / f"{name}.png", format="PNG")


def draw_dot(d: ImageDraw.ImageDraw, r: int = 8, color=(255, 255, 255, 235)) -> None:
    d.ellipse((C - r, C - r, C + r, C + r), fill=color)


def draw_ticks(d: ImageDraw.ImageDraw, gap: int, length: int, width: int, color=(255, 255, 255, 235)) -> None:
    hw = width // 2
    d.rectangle((C - gap - length, C - hw, C - gap, C + hw), fill=color)
    d.rectangle((C + gap, C - hw, C + gap + length, C + hw), fill=color)
    d.rectangle((C - hw, C - gap - length, C + hw, C - gap), fill=color)
    d.rectangle((C - hw, C + gap, C + hw, C + gap + length), fill=color)


def generate_damage_arcs() -> None:
    """4x4 atlas, clockwise from twelve o'clock. One HUD quad per hit."""
    atlas = Image.new("RGBA", (4 * FINAL, 4 * FINAL))
    for sector in range(16):
        tile, draw = new_canvas()
        angle = radians(22.5 * sector)

        def point(offset: int, radius: float) -> tuple[float, float]:
            a = angle + radians(offset)
            return C + radius * sin(a), C - radius * cos(a)

        # Taper both ends. A small inward tick marks the precise bearing.
        rim = [point(i, 221) for i in range(-32, 33)]
        inner = [point(i, 221 - 24 * (1 - (i / 32) ** 2)) for i in range(32, -33, -1)]
        for shape in (rim + inner, [point(-4, 187), point(0, 169), point(4, 187)]):
            draw.polygon(shape, fill="white", outline=(0, 0, 0, 190), width=3)
        atlas.paste(tile.resize((FINAL, FINAL), Image.Resampling.LANCZOS),
                    ((sector % 4) * FINAL, (sector // 4) * FINAL))
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    atlas.save(OUT_DIR / "damage-arcs.png")


def main() -> None:
    generate_damage_arcs()
    # rifle: classic precision tactical cross + center dot
    im, d = new_canvas()
    draw_ticks(d, 26, 62, 10)
    draw_dot(d, 7)
    save_crosshair(im, "crosshair-rifle")

    # prifle: crisp cross with thin outer brackets
    im, d = new_canvas()
    draw_ticks(d, 24, 54, 10)
    d.arc((C - 110, C - 110, C + 110, C + 110), 155, 205, fill=(255, 255, 255, 190), width=8)
    d.arc((C - 110, C - 110, C + 110, C + 110), -25, 25, fill=(255, 255, 255, 190), width=8)
    draw_dot(d, 7)
    save_crosshair(im, "crosshair-prifle")

    # mdriver: sharp sniper reticle with thin circle & dot
    im, d = new_canvas()
    d.ellipse((C - 115, C - 115, C + 115, C + 115), outline=(255, 255, 255, 200), width=8)
    draw_ticks(d, 28, 120, 8)
    draw_dot(d, 8)
    save_crosshair(im, "crosshair-mdriver")

    # lcannon: wide energy ring + segmented ticks
    im, d = new_canvas()
    d.ellipse((C - 140, C - 140, C + 140, C + 140), outline=(255, 255, 255, 210), width=10)
    draw_ticks(d, 96, 72, 10)
    draw_dot(d, 10)
    save_crosshair(im, "crosshair-lcannon")

    # lgun: sleek diamond + dot
    im, d = new_canvas()
    r = 78
    d.polygon([(C, C - r), (C + r, C), (C, C + r), (C - r, C)], outline=(255, 255, 255, 215), width=10)
    draw_dot(d, 8)
    save_crosshair(im, "crosshair-lgun")

    # chaingun: wide spread brackets
    im, d = new_canvas()
    draw_ticks(d, 48, 56, 12)
    draw_dot(d, 7)
    save_crosshair(im, "crosshair-chaingun")

    # flamer1: open cone ring
    im, d = new_canvas()
    d.ellipse((C - 110, C - 110, C + 110, C + 110), outline=(255, 255, 255, 190), width=10)
    draw_dot(d, 8)
    save_crosshair(im, "crosshair-flamer1")

    # psaw: close-quarters horizontal bite reticle (previously missing!)
    im, d = new_canvas()
    d.arc((C - 96, C - 96, C + 96, C + 96), 135, 225, fill=(255, 255, 255, 220), width=12)
    d.arc((C - 96, C - 96, C + 96, C + 96), -45, 45, fill=(255, 255, 255, 220), width=12)
    draw_dot(d, 10)
    save_crosshair(im, "crosshair-psaw")

    # alien: organic curved pincer brackets + dot
    im, d = new_canvas()
    d.arc((C - 95, C - 95, C + 95, C + 95), 140, 220, fill=(255, 255, 255, 225), width=12)
    d.arc((C - 95, C - 95, C + 95, C + 95), -40, 40, fill=(255, 255, 255, 225), width=12)
    draw_dot(d, 9)
    save_crosshair(im, "crosshair-alien")

    print(f"Generated damage arcs and 9 crisp {FINAL}x{FINAL} crosshairs in {OUT_DIR}")


if __name__ == "__main__":
    main()
