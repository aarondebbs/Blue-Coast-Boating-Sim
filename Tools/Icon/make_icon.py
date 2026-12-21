"""Frame the icon render: rounded square, title band, export PNG sizes + Windows .ico for the game executable."""
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

src, out_dir = sys.argv[1], sys.argv[2]
im = Image.open(src).convert("RGBA").resize((1024, 1024), Image.LANCZOS)
# bottom gradient band for the title
band = Image.new("RGBA", im.size, (0, 0, 0, 0))
d = ImageDraw.Draw(band)
for y in range(560, 1024):
    a = int(215 * min(1, (y - 560) / 300))
    d.line([(0, y), (1024, y)], fill=(2, 18, 48, a))
im = Image.alpha_composite(im, band)
d = ImageDraw.Draw(im)
def font(sz):
    for f in ["/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"]:
        try:
            return ImageFont.truetype(f, sz)
        except OSError:
            pass
    return ImageFont.load_default()
def centered(text, y, f, fill):
    w = d.textlength(text, font=f)
    d.text(((1024 - w) / 2 + 4, y + 4), text, font=f, fill=(0, 0, 0, 160))
    d.text(((1024 - w) / 2, y), text, font=f, fill=fill)
centered("BLUE COAST", 805, font(124), (255, 255, 255, 255))
centered("BOATING SIM", 945, font(56), (120, 205, 255, 255))
# rounded-square mask
mask = Image.new("L", im.size, 0)
ImageDraw.Draw(mask).rounded_rectangle([0, 0, 1023, 1023], radius=180, fill=255)
im.putalpha(mask)
im.save(f"{out_dir}/BlueCoast_icon_1024.png")
im.resize((256, 256), Image.LANCZOS).save(f"{out_dir}/BlueCoast_icon_256.png")
im.save(f"{out_dir}/BlueCoast.ico", sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (16, 16)])
print("ok")
