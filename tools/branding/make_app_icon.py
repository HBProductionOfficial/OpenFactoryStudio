"""Makes the program's icons from the 32x32 pixel-art logo, data/icons/ofs.png.

    python tools/branding/make_app_icon.py

The logo is drawn in tools/branding/ofs-icon.aseprite. After editing it, export it with
    aseprite -b tools/branding/ofs-icon.aseprite --save-as data/icons/ofs.png
and run this to rebuild src/app/ofs.ico, packaging/linux/icons, the installer's pictures in
packaging/windows/wizard and docs/logo.png (the README's).
Sizes that are a multiple of 32 repeat each pixel; the others are averaged from a bigger copy.
"""
import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
LOGO = ROOT / "data" / "icons" / "ofs.png"
ICO_SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
LINUX_SIZES = [16, 24, 32, 48, 64, 128, 256]
# Inno Setup's picture areas at 100% to 250% display scale. It picks the file closest to the area,
# so the logo is drawn whole-multiple and centered in a picture of exactly that size.
WIZARD_SMALL = [58, 77, 97, 116, 124, 143, 159]
WIZARD_LARGE = [(202, 386), (269, 515), (336, 643), (403, 772), (430, 824), (498, 953), (534, 1022)]


def scaled(logo: Image.Image, size: int) -> Image.Image:
    if size % logo.width == 0:
        return logo.resize((size, size), Image.Resampling.NEAREST)
    big = logo.width * size // math.gcd(logo.width, size)
    return logo.resize((big, big), Image.Resampling.NEAREST).resize((size, size), Image.Resampling.BOX)


def centered(logo: Image.Image, width: int, height: int, fill: float) -> Image.Image:
    times = max(1, int(width * fill) // logo.width)
    art = scaled(logo, logo.width * times)
    picture = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    picture.alpha_composite(art, ((width - art.width) // 2, (height - art.height) // 2))
    return picture


def main() -> None:
    with Image.open(LOGO) as image:
        logo = image.convert("RGBA")
    if logo.size != (32, 32):
        raise SystemExit(f"{LOGO} is {logo.width}x{logo.height}, not 32x32")

    frames = {size: scaled(logo, size) for size in ICO_SIZES}
    ico = ROOT / "src" / "app" / "ofs.ico"
    frames[256].save(ico, format="ICO", sizes=[(s, s) for s in ICO_SIZES],
                     append_images=[frames[s] for s in ICO_SIZES if s != 256])

    linux = ROOT / "packaging" / "linux" / "icons"
    linux.mkdir(exist_ok=True)
    for size in LINUX_SIZES:
        scaled(logo, size).save(linux / f"{size}.png", optimize=True)

    wizard = ROOT / "packaging" / "windows" / "wizard"
    wizard.mkdir(exist_ok=True)
    for size in WIZARD_SMALL:
        centered(logo, size, size, 0.9).save(wizard / f"small-{size}.png", optimize=True)
    for width, height in WIZARD_LARGE:
        centered(logo, width, height, 0.65).save(wizard / f"large-{width}.png", optimize=True)

    readme = ROOT / "docs" / "logo.png"
    frames[256].save(readme, optimize=True)
    print("wrote", ico, linux, wizard, "and", readme)


if __name__ == "__main__":
    main()
