#!/usr/bin/env python3
"""Generates the store images and the menu icon for LCD Racer.

Usage: python3 assets-src/make_store_assets.py   (from the repository root)
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
STORE = ROOT / "store"
RES = ROOT / "resources" / "images"
STORE.mkdir(exist_ok=True)
RES.mkdir(parents=True, exist_ok=True)

LCD_BG = (196, 204, 172)      # greenish-grey LCD background
LCD_ON = (28, 32, 26)
LCD_GHOST = (176, 184, 154)   # unlit segment
CASE = (34, 36, 40)           # watch case
ACCENT = (226, 60, 48)
FONT_B = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"


def car(d, x, y, w, h, color, facing_down=True, bg=LCD_BG):
    """Same car as in the game: body, 4 wheels and windscreen."""
    ww = max(2, w // 5)
    wh = h // 4
    d.rectangle([x + ww, y, x + w - ww - 1, y + h - 1], fill=color)
    for wx in (x, x + w - ww):
        d.rectangle([wx, y + h // 8, wx + ww - 1, y + h // 8 + wh - 1], fill=color)
        d.rectangle([wx, y + h - h // 8 - wh, wx + ww - 1, y + h - h // 8 - 1], fill=color)
    if color != LCD_GHOST:
        sw = w - 2 * ww - max(4, w // 8)
        sh = max(2, h // 6)
        sy = y + h - h // 4 - sh if facing_down else y + h // 4
        sx = x + (w - sw) // 2
        if sw > 0:
            d.rectangle([sx, sy, sx + sw - 1, sy + sh - 1], fill=bg)


def lcd_screen(img, box, grid, player, tick=0, score=None):
    """Draws the game screen (3 lanes x 6 rows) inside box."""
    d = ImageDraw.Draw(img)
    x0, y0, x1, y1 = box
    W, H = x1 - x0, y1 - y0
    d.rectangle(box, fill=LCD_BG)
    header = 0
    if score is not None:
        header = H // 7
        f = ImageFont.truetype(FONT_B, int(header * 0.8))
        d.text((x0 + W * 0.04, y0 + header * 0.05), f"{score:03d}", font=f, fill=LCD_ON)
        sz = header // 3
        for i in range(3):
            rx = x1 - W * 0.04 - (i + 1) * (sz + sz // 2)
            d.rectangle([rx, y0 + (header - sz) // 2, rx + sz, y0 + (header + sz) // 2], fill=LCD_ON)
        d.line([x0, y0 + header - 1, x1, y0 + header - 1], fill=LCD_ON, width=max(1, W // 150))
    side = W // 10
    fx0, fy0 = x0 + side, y0 + header
    fw, fh = W - 2 * side, H - header
    cw, ch = fw / 3, fh / 6
    lw = max(1, W // 150)
    # road edges and roadside markings
    for ex, mx in ((fx0 - 2 * lw, fx0 - 5 * lw), (fx0 + fw + lw, fx0 + fw + 3 * lw)):
        d.line([ex, fy0, ex, y1], fill=LCD_ON, width=lw)
        seg = ch / 2
        yy = fy0 - seg + (tick % 2) * seg
        while yy < y1:
            a, b = max(yy, fy0), min(yy + seg, y1)
            if b > a:
                d.rectangle([mx, a, mx + 2 * lw, b], fill=LCD_ON)
            yy += 2 * seg
    for l in (1, 2):
        lx = fx0 + l * cw
        yy = fy0
        while yy < y1:
            d.line([lx, yy, lx, min(yy + 2 * lw, y1)], fill=LCD_ON, width=lw)
            yy += 6 * lw
    for r in range(6):
        for l in range(3):
            on = grid[r][l] or (r == 5 and l == player)
            w, h = int(cw * 0.6), int(ch * 0.8)
            cx = int(fx0 + l * cw + (cw - w) / 2)
            cy = int(fy0 + r * ch + (ch - h) / 2)
            car(d, cx, cy, w, h, LCD_ON if on else LCD_GHOST, facing_down=not (r == 5 and l == player))


GRID = [
    [0, 0, 1],
    [1, 0, 0],
    [0, 0, 0],
    [0, 1, 1],
    [0, 0, 0],
    [1, 0, 0],
]


def device(size, pad, radius):
    """Watch case with the LCD screen inside."""
    img = Image.new("RGBA", size, (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, size[0] - 1, size[1] - 1], radius=radius, fill=CASE)
    return img, (pad, pad, size[0] - pad, size[1] - pad)


def icon(n):
    img, box = device((n, n), max(2, n // 12), n // 5)
    d = ImageDraw.Draw(img)
    x0, y0, x1, y1 = box
    d.rectangle(box, fill=LCD_BG)
    W = x1 - x0
    # simplified road: two edges, the player and a rival
    lw = max(1, W // 24)
    d.rectangle([x0 + W * 0.08, y0, x0 + W * 0.08 + lw, y1], fill=LCD_ON)
    d.rectangle([x1 - W * 0.08 - lw, y0, x1 - W * 0.08, y1], fill=LCD_ON)
    for k in range(4):
        yy = y0 + k * (y1 - y0) / 4
        d.rectangle([x0 + W * 0.5 - lw / 2, yy, x0 + W * 0.5 + lw / 2, yy + (y1 - y0) / 8], fill=LCD_ON)
    cw, chh = int(W * 0.28), int(W * 0.42)
    car(d, int(x0 + W * 0.13), int(y0 + W * 0.05), cw, int(chh * 0.85), LCD_ON, True)
    car(d, int(x0 + W * 0.58), int(y1 - chh - W * 0.05), cw, chh, LCD_ON, False)
    return img


def banner():
    W, H = 720, 320
    img = Image.new("RGB", (W, H), CASE)
    d = ImageDraw.Draw(img)
    # speed stripes
    for i, y in enumerate(range(40, H, 46)):
        d.rectangle([0, y, 60 + (i * 53) % 200, y + 6], fill=(52, 55, 60))
    # screen on the right
    scr = Image.new("RGB", (190, 222), CASE)
    lcd_screen(scr, (0, 0, 190, 222), GRID, player=1, score=42)
    frame = Image.new("RGB", (214, 246), (60, 63, 70))
    ImageDraw.Draw(frame).rounded_rectangle([0, 0, 213, 245], radius=18, fill=(70, 74, 82))
    frame.paste(scr, (12, 12))
    img.paste(frame, (W - 214 - 60, (H - 246) // 2))
    # title
    f_big = ImageFont.truetype(FONT_B, 76)
    f_mid = ImageFont.truetype(FONT_B, 24)
    d.text((48, 78), "LCD", font=f_big, fill=LCD_BG)
    d.text((48, 150), "RACER", font=f_big, fill=ACCENT)
    d.text((52, 248), "Dodge. Speed up. Beat it.", font=f_mid, fill=(170, 176, 160))
    return img


def menu_icon():
    # 25x25 black and white, for the watch menu
    img = Image.new("RGBA", (25, 25), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    black = (0, 0, 0, 255)
    d.line([1, 0, 1, 24], fill=black)
    d.line([23, 0, 23, 24], fill=black)
    for y in (0, 8, 16):
        d.line([12, y, 12, y + 3], fill=black)
    car(d, 3, 1, 8, 10, black, True, bg=(255, 255, 255, 255))
    car(d, 14, 12, 8, 12, black, False, bg=(255, 255, 255, 255))
    return img


icon(144).save(STORE / "icon-large-144.png")
icon(48).save(STORE / "icon-small-48.png")
banner().save(STORE / "banner-720x320.png")
menu_icon().save(RES / "menu_icon.png")
print("OK:", *sorted(p.name for p in STORE.glob("*.png")), "resources/images/menu_icon.png")
