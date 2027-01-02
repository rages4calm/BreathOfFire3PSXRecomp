"""The program icon and the launcher's picture.  python tools/make_art.py

The icon is the III of the logo; the picture is drawn here, in the logo's colours: its water turning in the dark, and its fire winding up out of it."""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]

def icon():
    """docs/images/three.png, the III of the logo without its letters, standing in deep water at night."""
    three = Image.open(ROOT / "docs/images/three.png").convert("RGBA")
    side = 512
    plate = Image.new("L", (side * 2, side * 2))
    ImageDraw.Draw(plate).rounded_rectangle((8, 8, side * 2 - 9, side * 2 - 9), 190, fill=255)
    plate = plate.resize((side, side), Image.LANCZOS)

    def put(ground, width, height):
        """In the middle; what reaches over the edge is cut off."""
        large = Image.new("RGBA", (ground.width * 2, ground.height * 2))
        large.alpha_composite(three.resize((width, height), Image.LANCZOS), ((large.width - width) // 2, (large.height - height) // 2))
        ground.alpha_composite(large.crop((ground.width // 2, ground.height // 2, ground.width // 2 * 3, ground.height // 2 * 3)))
        return ground

    def whole(width, height):
        ground = Image.new("RGBA", (side, side))
        for y in range(side):
            t = y / side
            ground.paste((int(7 + 4 * t), int(22 + 22 * t), int(38 + 34 * t), 255), (0, y, side, y + 1))
        put(ground, width, height).putalpha(plate)
        return ground

    out, near = whole(584, 430), whole(820, 522)             # near: for the small sizes, where three thin pillars would run together
    put(Image.new("RGBA", (432, 432)), 360, 222).save(ROOT / "launcher/android/Resources/mipmap-xxxhdpi/icon_foreground.png")   # Android cuts its own shape out of the middle two thirds
    sizes = (16, 24, 32, 48, 64, 128, 256)
    pictures = [(near if n <= 48 else out).resize((n, n), Image.LANCZOS) for n in sizes]
    pictures[-1].save(ROOT / "assets/bof3.ico", sizes=[(n, n) for n in sizes], append_images=pictures[:-1])
    return out


def scene():
    """1600 x 900 on the launcher's ground, empty on the left where the title goes: a whirlpool, and fire winding up out of it."""
    w, h, ground = 1600, 900, np.array([8, 26, 36], float)
    rnd = np.random.default_rng(3)
    light = np.zeros((h, w, 3))
    middle, level = 1110.0, 640.0

    def put(x, y, colour, strength):
        """Adds light at points between the pixels."""
        x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
        fx, fy = x - x0, y - y0
        for dx, dy, part in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
            xi, yi = x0 + dx, y0 + dy
            ok = (xi >= 0) & (xi < w) & (yi >= 0) & (yi < h)
            for c in range(3):
                np.add.at(light[:, :, c], (yi[ok], xi[ok]), (part * strength)[ok] * colour[c])

    # water: many thin currents, each a turning line that winds inwards and down
    for i in range(1500):
        t = np.linspace(0, 1, 900)
        reach = rnd.uniform(0.10, 1.0) ** 0.75
        start, far = rnd.uniform(0, 2 * np.pi), rnd.uniform(0.5, 2.4)
        r = (90 + 370 * reach) * (1 - 0.16 * t * far) + 6 * np.sin(t * rnd.uniform(3, 8) + start)
        a = start + t * far + (1 - reach) * 2.2
        depth = 46 * (1 - np.clip(r / 460, 0, 1)) ** 1.6
        x, y = middle + np.cos(a) * r, level + np.sin(a) * r * 0.27 + depth
        near = 0.55 + 0.45 * np.sin(a)
        deep = rnd.random() ** 1.3
        colour = np.array([20 + 150 * deep ** 3, 95 + 135 * deep, 190 + 60 * deep])
        put(x, y, colour, 0.075 * near * np.sin(np.pi * t) * rnd.uniform(0.3, 1.0) * (0.35 + 0.65 * reach))
    # fire: loose strands winding upwards, wider at the foot, thinning out
    for i in range(900):
        t = np.linspace(0, 1, 1100)
        start, turns = rnd.integers(0, 3) * 2 * np.pi / 3 + rnd.normal(0, 0.42), 1.7
        up = t * rnd.uniform(0.45, 1.0)
        r = (165 - 125 * up ** 0.8) * (1 + rnd.normal(0, 0.13)) + 14 * np.sin(t * rnd.uniform(2, 6) + start) * t
        a = start + up * turns * 2 * np.pi
        x, y = middle + np.cos(a) * r, level + 14 - up * 580 + np.sin(a) * r * (0.27 - 0.17 * np.clip(up * 5, 0, 1))
        heat = rnd.random()
        colour = np.array([255, 26 + 135 * heat ** 2, 10 + 40 * heat ** 3])
        put(x, y, colour, 0.13 * (0.62 + 0.38 * np.sin(a)) * np.clip(t * 9, 0, 1) * (1 - t) ** 1.3 * rnd.uniform(0.3, 1.0))
    # sparks
    for i in range(170):
        up = rnd.random() ** 0.8
        a, r = rnd.uniform(0, 2 * np.pi), (330 - 190 * up) * rnd.uniform(0.2, 1.0)
        x, y, long = middle + np.cos(a) * r, level - up * 590 + np.sin(a) * r * 0.2, rnd.uniform(3, 12)
        t = np.linspace(0, 1, 60)
        put(x + t * rnd.uniform(-4, 4), y - t * long, np.array([255, rnd.uniform(110, 210), 50]), 0.34 * rnd.uniform(0.2, 1.0) ** 2 * np.sin(np.pi * t))

    def soft(radius, strength):
        """The same light seen through haze: blurred small, for speed."""
        small = light[:h // 4 * 4].reshape(h // 4, 4, w // 4, 4, 3).mean((1, 3))
        reach = np.arange(-radius, radius + 1)
        bell = np.exp(-0.5 * (reach / (radius / 4)) ** 2)
        for axis in (0, 1):
            small = np.apply_along_axis(np.convolve, axis, small, bell / bell.sum(), "same")
        big = [np.asarray(Image.fromarray(small[:, :, c].astype(np.float32)).resize((w, h), Image.BICUBIC)) for c in range(3)]
        return np.dstack(big) * strength

    out = light + soft(14, 0.8) + soft(80, 1.5)
    out = 255 * (1 - np.exp(-out / 185))                       # bright spots round off instead of turning white
    x, y = np.meshgrid(np.arange(w), np.arange(h))
    keep = np.clip((x - 430) / 330, 0, 1) * np.clip((w - x) / 130, 0, 1) * np.clip(y / 90, 0, 1) * np.clip((h - y) / 110, 0, 1)
    keep = (keep * keep * (3 - 2 * keep))[:, :, None]
    out = np.clip(ground + out * keep, 0, 255).astype(np.uint8)
    picture = Image.fromarray(out)
    picture.save(ROOT / "launcher/scene.jpg", quality=90)
    return picture


def main():
    return icon(), scene()


if __name__ == "__main__":
    main()
