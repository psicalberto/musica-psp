# Genera ICON0.PNG (144x80) para el menu de la PSP. Uso: python3 make_icon.py <carpeta_fuentes> <salida>
import sys
from PIL import Image, ImageDraw, ImageFont
S = 4  # dibujar a 4x y reducir para suavizar bordes
W, H = 144 * S, 80 * S
im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
d = ImageDraw.Draw(im)
d.rounded_rectangle([0, 0, W - 1, H - 1], radius=10 * S, fill=(11, 11, 12, 255), outline=(38, 38, 43, 255), width=S)
cx, cy, r = 40 * S, 40 * S, 31 * S
d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(17, 17, 19, 255))
for k in range(28, 12, -3):
    rr = k * S
    d.ellipse([cx - rr, cy - rr, cx + rr, cy + rr], outline=(32, 32, 37, 255), width=S // 2 or 1)
rl = 12 * S
d.ellipse([cx - rl, cy - rl, cx + rl, cy + rl], fill=(255, 138, 61, 255))
d.ellipse([cx - 2 * S, cy - 2 * S, cx + 2 * S, cy + 2 * S], fill=(11, 11, 12, 255))
d.line([cx + 22 * S, cy - 26 * S, cx + 10 * S, cy + 4 * S], fill=(200, 200, 206, 255), width=2 * S)
fb = ImageFont.truetype(sys.argv[1] + "/OpenSans-Bold.ttf", 17 * S)
fr = ImageFont.truetype(sys.argv[1] + "/OpenSans-Bold.ttf", 8 * S)
d.text((78 * S, 20 * S), "Música", font=fb, fill=(242, 242, 242, 255))
d.text((79 * S, 46 * S), "MP3 OGG FLAC", font=fr, fill=(255, 138, 61, 255))
im.resize((144, 80), Image.LANCZOS).save(sys.argv[2])
