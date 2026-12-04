"""Generate the XMB images: ICON0 (game list icon), PIC0 (description), PIC1 (background).

Text uses the PSP debug font (pspsdk src/debug/font.c, BSD), the same one pspfetch draws with.
Usage: python3 assets/make_assets.py assets   (needs Pillow)
"""
import re
import sys
import urllib.request

from PIL import Image

FONT_URL = "https://raw.githubusercontent.com/pspdev/pspsdk/master/src/debug/font.c"

out = sys.argv[1]
src = urllib.request.urlopen(FONT_URL).read().decode()
body = src[src.index("msx[]"):]
font = b"".join(bytes(int(h, 16) for h in re.findall(r"\\x([0-9a-fA-F]{2})", s)) for s in re.findall(r'"([^"]*)"', body))
font += b"\0"  # the C string literal's terminator is the last glyph byte
assert len(font) == 256 * 8, len(font)

BLUE = (0, 192, 255, 255)
AMBER = (255, 200, 0, 255)
WHITE = (255, 255, 255, 255)
GRAY = (160, 160, 160, 255)
SHADOW = (0, 0, 0, 200)
PAL = [(0, 0, 0), (170, 0, 0), (0, 170, 0), (170, 170, 0), (0, 0, 170), (170, 0, 170), (0, 170, 170), (170, 170, 170),
       (85, 85, 85), (255, 85, 85), (85, 255, 85), (255, 255, 85), (85, 85, 255), (255, 85, 255), (85, 255, 255), (255, 255, 255)]


def text(img, x, y, s, color, scale=1, shadow=False):
    if shadow:
        text(img, x + scale, y + scale, s, SHADOW, scale)
    px = img.load()
    for i, ch in enumerate(s):
        glyph = font[ord(ch) * 8:ord(ch) * 8 + 8]
        for gy, row in enumerate(glyph):
            for gx in range(8):
                if row & (0x80 >> gx):
                    for dy in range(scale):
                        for dx in range(scale):
                            px[x + (i * 8 + gx) * scale + dx, y + gy * scale + dy] = color


def width(s, scale=1):
    return len(s) * 8 * scale


# ICON0: 144x80, game list thumbnail.
icon = Image.new("RGBA", (144, 80), (8, 12, 24, 255))
px = icon.load()
for x in range(144):
    px[x, 0] = px[x, 79] = BLUE
for y in range(80):
    px[0, y] = px[143, y] = BLUE
text(icon, (144 - width("pspfetch", 2)) // 2, 10, "pspfetch", AMBER, 2)
text(icon, (144 - width("system info")) // 2, 34, "system info", GRAY)
for row in range(2):
    for c in range(8):
        for y in range(52 + row * 8, 60 + row * 8):
            for x in range(8 + c * 16, 24 + c * 16):
                px[x, y] = PAL[row * 8 + c] + (255,)
icon.save(f"{out}/ICON0.PNG")

# PIC0: 310x180, description shown over the background when the game is selected.
pic0 = Image.new("RGBA", (310, 180), (0, 0, 0, 0))
text(pic0, 0, 0, "pspfetch", AMBER, 2, shadow=True)
lines = [
    ("neofetch-style system info", WHITE),
    ("", None),
    ("- Model, motherboard and CFW", WHITE),
    ("- Firmware, CPU, RAM, storage", WHITE),
    ("- Battery health and WiFi profiles", WHITE),
    ("- Games, ISOs and plugins", WHITE),
    ("", None),
    ("[] screenshot     X exit", BLUE),
]
for i, (s, color) in enumerate(lines):
    if s:
        assert width(s) <= 308, s
        text(pic0, 0, 28 + i * 14, s, color, shadow=True)
pic0.save(f"{out}/PIC0.PNG")

# PIC1: 480x272 background, a dark terminal-like gradient.
pic1 = Image.new("RGB", (480, 272))
px = pic1.load()
for y in range(272):
    t = y / 271
    shade = (int(4 + 6 * t), int(8 + 14 * t), int(20 + 36 * t))
    dim = tuple(c * 3 // 4 for c in shade) if y % 2 else shade  # faint scanlines
    for x in range(480):
        px[x, y] = dim
pic1.save(f"{out}/PIC1.PNG")
