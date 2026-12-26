"""Regenerates the HZR app icon in resources/icon from the title font.

    python3 tools/icon/make_icon.py

Needs Pillow.  Outputs icon_1024.png, icon_256.png, visualhzr.ico and the installer's
wizard_small(.2x).bmp.
"""
import os
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FONT = os.path.join(ROOT, "resources", "fonts", "PlanetKosmos.ttf")
OUT = os.path.join(ROOT, "resources", "icon")

# no orange: white + orange on black reads like a well-known adult site's logo
BRAND = (200, 255, 46, 255)      # acid lime
LINE = (46, 230, 255, 255)       # cyan
S = 1024


def tile():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # soft shadow, then the dark rounded tile with a faint top light
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle((40, 52, S - 40, S - 28), radius=200, fill=(0, 0, 0, 140))
    img.alpha_composite(sh.filter(ImageFilter.GaussianBlur(18)))
    body = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(body)
    d.rounded_rectangle((32, 32, S - 32, S - 32), radius=196, fill=(36, 37, 40, 255))
    grad = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(grad)
    for y in range(32, S // 2):
        a = int(26 * (1.0 - (y - 32) / (S / 2 - 32)))
        gd.line((32, y, S - 32, y), fill=(255, 255, 255, a))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle((32, 32, S - 32, S - 32), radius=196, fill=255)
    body.alpha_composite(Image.composite(grad, Image.new("RGBA", (S, S), (0, 0, 0, 0)), mask))
    ImageDraw.Draw(body).rounded_rectangle((34, 34, S - 34, S - 34), radius=194, outline=(70, 72, 78, 255), width=6)
    img.alpha_composite(body)
    return img


def wordmark(img):
    d = ImageDraw.Draw(img)
    size = 420
    font = ImageFont.truetype(FONT, size)
    while d.textlength("HZR", font=font) > S * 0.74:
        size -= 8
        font = ImageFont.truetype(FONT, size)
    w = d.textlength("HZR", font=font)
    l, t, r, b = d.textbbox((0, 0), "HZR", font=font)
    x = (S - w) / 2
    y = S * 0.47 - (t + b) / 2
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).text((x, y), "HZR", font=font, fill=(200, 255, 46, 120))
    img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(22)))
    d.text((x, y), "HZR", font=font, fill=BRAND)
    uy = y + b + 70
    d.rounded_rectangle((S * 0.22, uy, S * 0.78, uy + 26), radius=13, fill=LINE)


def main():
    img = tile()
    wordmark(img)
    img.save(os.path.join(OUT, "icon_1024.png"))
    img.resize((256, 256), Image.LANCZOS).save(os.path.join(OUT, "icon_256.png"))
    img.save(os.path.join(OUT, "visualhzr.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    for name, px in (("wizard_small.bmp", 58), ("wizard_small_2x.bmp", 116)):
        inner = px - 4
        ic = img.resize((inner, inner), Image.LANCZOS)
        bg = Image.new("RGB", (px, px), (255, 255, 255))
        bg.paste(ic, (2, 2), ic)
        bg.save(os.path.join(OUT, name))


if __name__ == "__main__":
    main()
