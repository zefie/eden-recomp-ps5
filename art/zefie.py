"""The "zefie" start screen: the picture with the name in italics centered under it, on black.
Shown at 448x448 of the game's 1280x720, like the Q logo, so three times that size is sharp in 4K."""
import os, sys
from PIL import Image, ImageDraw, ImageFont
SIZE = 1344
def zefie(picture=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'zefiSip2k.png')):
    im = Image.new('RGBA', (SIZE, SIZE), (0, 0, 0, 255))
    side = 1080
    p = Image.open(picture).convert('RGBA').resize((side, side), Image.LANCZOS)
    im.alpha_composite(p, ((SIZE - side) // 2, 0))
    font = ImageFont.truetype('/usr/share/fonts/truetype/lato/Lato-SemiboldItalic.ttf', 190)
    d = ImageDraw.Draw(im)
    l, t, r, b = d.textbbox((0, 0), 'zefie', font=font)
    d.text(((SIZE - (r - l)) / 2 - l, 1110 + (SIZE - 1110 - (b - t)) / 2 - t), 'zefie', font=font, fill=(255, 255, 255, 255))
    return im
