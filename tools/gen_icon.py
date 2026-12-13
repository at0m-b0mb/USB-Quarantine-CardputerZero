#!/usr/bin/env python3
"""Draw the USB Quarantine icon: a USB stick seen from the side, opened into
what is inside it, on a black tile with a gold rim.

The drawing is the app's own signature, the one every reading carries: the
plug, and behind it one block for each part the device has. The gold block is
the part it looks like. The red one is the part that has no business being
there. The black tile and gold rim are the family the other Cardputer Zero
apps' icons belong to, so they sit together in the launcher.

    python3 -I tools/gen_icon.py

Writes app/assets/images/store-icon.png (256, the store listing) and
usb-quarantine_100.png (100, the APPLaunch launcher) from one drawing, so they
always match. Drawn at 1024 and reduced, so every edge is anti-aliased.
"""
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "app" / "assets" / "images"

S = 1024
GOLD_TOP = (250, 226, 150)   # light catching the top
GOLD_MID = (220, 178, 76)
GOLD_LOW = (150, 106, 26)    # brass in shadow
RED_TOP = (238, 150, 140)
RED_MID = (206, 84, 78)
RED_LOW = (128, 36, 36)
TILE_IN = (34, 29, 20)       # a warm black, lit from the middle
TILE_OUT = (3, 3, 3)

Y0, Y1 = 372, 652            # the stick's top and bottom
SHELL = (132, Y0 + 34, 372, Y1 - 34)   # the metal plug, a little slimmer than the body
BLOCK_A = (392, Y0, 628, Y1)           # the part it looks like
BLOCK_B = (656, Y0, 892, Y1)           # the part that should not be there


def vertical(top, mid, low, y0=0, y1=S):
    g = Image.new("RGB", (1, S))
    for y in range(S):
        t = min(1.0, max(0.0, (y - y0) / max(1, (y1 - y0))))
        if t < 0.45:
            a, b, u = top, mid, t / 0.45
        else:
            a, b, u = mid, low, (t - 0.45) / 0.55
        g.putpixel((0, y), tuple(round(a[i] + (b[i] - a[i]) * u) for i in range(3)))
    return g.resize((S, S))


def radial_tile():
    small = 256
    im = Image.new("RGB", (small, small))
    cx, cy = (small - 1) / 2, small * 0.46
    for y in range(small):
        for x in range(small):
            r = min(1.0, math.hypot(x - cx, y - cy) / (small * 0.66))
            im.putpixel((x, y), tuple(round(TILE_IN[i] + (TILE_OUT[i] - TILE_IN[i]) * r) for i in range(3)))
    return im.resize((S, S), Image.BICUBIC)


def mask(draw_fn):
    m = Image.new("L", (S, S), 0)
    draw_fn(ImageDraw.Draw(m))
    return m


def shell_mask():
    """The metal plug: a frame, open inside, with the two square holes."""
    def f(d):
        d.rounded_rectangle(SHELL, radius=20, outline=255, width=30)
        x0, y0, _x1, y1 = SHELL
        mid = (y0 + y1) // 2
        for cy in (mid - 46, mid + 46):
            d.rounded_rectangle([x0 + 84, cy - 22, x0 + 150, cy + 22], radius=6, fill=255)
    return mask(f)


def block_a_mask():
    """A ring: the part it says it is, and is."""
    return mask(lambda d: d.rounded_rectangle(BLOCK_A, radius=34, outline=255, width=30))


def block_b_mask():
    """Solid, with three keys cut out of it: the part that can type."""
    solid = mask(lambda d: d.rounded_rectangle(BLOCK_B, radius=34, fill=255))
    x0, y0, x1, y1 = BLOCK_B
    def keys(d):
        w, gap = 46, 18
        left = (x0 + x1) // 2 - (3 * w + 2 * gap) // 2
        top = (y0 + y1) // 2 - 54
        for i in range(3):
            d.rounded_rectangle([left + i * (w + gap), top, left + i * (w + gap) + w, top + w], radius=9, fill=255)
        d.rounded_rectangle([left, top + w + gap, left + 3 * w + 2 * gap, top + 2 * w + gap - 6], radius=9, fill=255)
    return ImageChops.subtract(solid, mask(keys))


def draw(size):
    radius = 210
    tile = mask(lambda d: d.rounded_rectangle([0, 0, S - 1, S - 1], radius=radius, fill=255))
    rim = 22
    inner = mask(lambda d: d.rounded_rectangle([rim, rim, S - 1 - rim, S - 1 - rim], radius=radius - rim, fill=255))

    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    im.paste(vertical(GOLD_TOP, GOLD_MID, GOLD_LOW), (0, 0), tile)   # the rim
    im.paste(radial_tile(), (0, 0), inner)

    shell, a, b = shell_mask(), block_a_mask(), block_b_mask()

    # a faint heat round the red block: it is the one to look at
    halo = mask(lambda d: d.ellipse([BLOCK_B[0] - 110, Y0 - 110, BLOCK_B[2] + 110, Y1 + 110], fill=80))
    halo = ImageChops.multiply(halo.filter(ImageFilter.GaussianBlur(80)), inner)
    im.paste((190, 60, 50), (0, 0), halo)

    # everything casts a soft shadow on the tile
    everything = ImageChops.lighter(ImageChops.lighter(shell, a), b)
    shadow = everything.filter(ImageFilter.GaussianBlur(18)).point(lambda v: v * 0.55)
    im.paste((0, 0, 0), (0, 0), ImageChops.multiply(ImageChops.offset(shadow, 8, 14), inner))

    gold = vertical(GOLD_TOP, GOLD_MID, GOLD_LOW, Y0 - 20, Y1 + 20)
    im.paste(gold, (0, 0), shell)
    im.paste(gold, (0, 0), a)
    im.paste(vertical(RED_TOP, RED_MID, RED_LOW, Y0 - 20, Y1 + 20), (0, 0), b)

    # light along the top edge of each piece, kept inside it
    hi = mask(lambda d: [d.rounded_rectangle([box[0] + 26, box[1] + 6, box[2] - 26, box[1] + 20], radius=7, fill=150)
                         for box in (SHELL, BLOCK_A, BLOCK_B)])
    hi = ImageChops.multiply(hi.filter(ImageFilter.GaussianBlur(5)), everything)
    im.paste((255, 248, 222), (0, 0), hi)
    return im.resize((size, size), Image.LANCZOS)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    draw(256).save(OUT / "store-icon.png")
    draw(100).save(OUT / "usb-quarantine_100.png")
    print("icons written to", OUT)


if __name__ == "__main__":
    main()
