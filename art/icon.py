#!/usr/bin/env python3
"""Draws ps5/sce_sys/icon0.png: our own picture, nothing from the game."""
import math, random, os
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops
N = 1024; random.seed(5)
im = Image.new('RGB', (N, N), (4, 6, 14))
glow = Image.new('RGB', (N, N)); d = ImageDraw.Draw(glow)
cx, cy = N/2, N*0.43
for ring in range(7):
    k = 20 + ring*10; r = 70 + ring*42
    for i in range(k):
        a = i/k*2*math.pi + ring*0.37; s = 5 + ring*1.6
        x, y = cx + r*math.cos(a), cy + r*math.sin(a)
        c = (int(140+100*math.cos(a)), int(200+40*math.sin(a*2)), 255)
        c = tuple(int(v*(1-ring*0.09)) for v in c)
        d.ellipse((x-s, y-s, x+s, y+s), fill=c)
        d.line((cx+(r-34)*math.cos(a-.2), cy+(r-34)*math.sin(a-.2), x, y), fill=tuple(v//3 for v in c), width=2)
d.ellipse((cx-46, cy-46, cx+46, cy+46), fill=(255, 255, 255))
for blur in (0, 6, 24, 70):
    im = ImageChops.add(im, glow.filter(ImageFilter.GaussianBlur(blur)) if blur else glow)
f = None
for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-ExtraLight.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'):
    if os.path.exists(p): f = ImageFont.truetype(p, 74); break
t = 'CHILD  OF  EDEN'; d = ImageDraw.Draw(im); w = d.textlength(t, font=f)
d.text(((N-w)/2, N*0.87), t, font=f, fill=(235, 242, 255))
im.resize((512, 512), Image.LANCZOS).save(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ps5', 'sce_sys', 'icon0.png'))
