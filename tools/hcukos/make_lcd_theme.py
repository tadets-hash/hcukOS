#!/usr/bin/env python3
"""hcukOS beta2: build the NerdQX LCD theme in the HashChaserUK brand colours.

- initscreen2 (boot splash)  = scaled recreation of hashchaseruk-banner.jpg + hcukOS wordmark
- other NerdQX screens       = stock artwork recoloured: purple -> brand orange, blue -> gold,
                               black/dark grey -> deep navy (light panels stay light so the
                               black LVGL labels keep their contrast)
Writes PNGs to main/displays/images/themes/NerdQX/Raw Images/hcukos/ and regenerates the
ui_img_NerdQX_*_png.c files (RGB565 big-endian, same as the upstream converter).
The original purple PNGs stay untouched in Raw Images/ (revert = git checkout the .c files).
"""
import colorsys, os, sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
THEME = os.path.join(ROOT, 'main/displays/images/themes/NerdQX')
RAW = os.path.join(THEME, 'Raw Images')
OUT = os.path.join(RAW, 'hcukos')
VERSION = sys.argv[1] if len(sys.argv) > 1 else 'v1.1.3-hc.beta2'

# colours sampled from hashchaseruk-banner.jpg (median of each colour cluster)
NAVY_DARK = (2, 19, 45)      # #02132D corners
NAVY = (3, 23, 54)           # #031736 body
NAVY_LIGHT = (19, 41, 75)    # #13294B
ORANGE = (231, 95, 9)        # #E75F09 "UK", pickaxe
ORANGE_HI = (242, 106, 27)   # #F26A1B
GOLD = (211, 160, 73)        # #D3A049 "SORTEM VENOR", rims
WHITE = (246, 245, 245)

FONT_BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
OPEN_SANS = os.path.join(ROOT, 'main/displays/images/fonts_originals/OpenSans-Bold.ttf')


def font(path, size):
    try:
        return ImageFont.truetype(path, size)
    except OSError:
        return ImageFont.truetype(FONT_BOLD, size)


def brand_splash():
    """320x170 boot splash from the banner."""
    ban = Image.open(os.path.join(HERE, 'hashchaseruk-banner.jpg')).convert('RGB')
    W, H = ban.size
    # crop the logo row (pickaxe .. coins) at the LCD aspect ratio
    cw = int(W * 0.95)
    ch = int(cw * 170 / 320)
    cx, cy = W // 2, int(H * 0.50)
    box = (cx - cw // 2, cy - ch // 2 - 10, cx + cw // 2, cy + ch // 2 - 10)
    img = ban.crop(box).resize((320, 170), Image.LANCZOS)
    d = ImageDraw.Draw(img)
    # footer band with the OS wordmark and version
    f = font(OPEN_SANS, 15)
    fv = font(OPEN_SANS, 11)
    y = 146
    d.line([(20, y - 6), (300, y - 6)], fill=GOLD, width=1)
    x = 20
    d.text((x, y), 'hcuk', font=f, fill=WHITE)
    x += d.textlength('hcuk', font=f)
    d.text((x, y), 'OS', font=f, fill=ORANGE_HI)
    v = VERSION
    d.text((300 - d.textlength(v, font=fv), y + 3), v, font=fv, fill=GOLD)
    return img


def recolor_px(r, g, b):
    h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
    hd = h * 360
    # purple / violet accents -> orange (keep brightness relationship)
    if 245 <= hd <= 300 and s > 0.30:
        oh, os_, ov = colorsys.rgb_to_hsv(*(c / 255 for c in ORANGE_HI))
        nv = min(1.0, ov * (v / 0.89) if v < 0.89 else ov + (v - 0.89))
        rr, gg, bb = colorsys.hsv_to_rgb(oh, min(1.0, os_ * (s / 0.97 if s < 0.97 else 1)), nv)
        return int(rr * 255), int(gg * 255), int(bb * 255)
    # pale lilac highlights -> pale gold
    if 245 <= hd <= 300 and 0.08 < s <= 0.30:
        gh, gs, gv = colorsys.rgb_to_hsv(*(c / 255 for c in GOLD))
        rr, gg, bb = colorsys.hsv_to_rgb(gh, s * 1.2, v)
        return int(rr * 255), int(gg * 255), int(bb * 255)
    # blue panels (temperature) -> gold
    if 200 <= hd < 245 and s > 0.35:
        gh, gs, gv = colorsys.rgb_to_hsv(*(c / 255 for c in GOLD))
        rr, gg, bb = colorsys.hsv_to_rgb(gh, gs, min(1.0, gv * (v / 0.80)))
        return int(rr * 255), int(gg * 255), int(bb * 255)
    # black / dark neutral background -> navy gradient
    if s < 0.25 and v < 0.32:
        t = v / 0.32
        return tuple(int(NAVY_DARK[i] + (NAVY_LIGHT[i] - NAVY_DARK[i]) * t * 1.15) for i in range(3))
    return r, g, b


def recolor(path):
    im = Image.open(path)
    alpha = im.mode == 'RGBA'
    im = im.convert('RGBA')
    px = im.load()
    cache = {}
    for y in range(im.size[1]):
        for x in range(im.size[0]):
            r, g, b, a = px[x, y]
            k = (r, g, b)
            if k not in cache:
                cache[k] = recolor_px(r, g, b)
            nr, ng, nb = cache[k]
            px[x, y] = (nr, ng, nb, a)
    return im if alpha else im.convert('RGB')


def write_c(img, screen):
    """same output format as Converter Tool/convert_single.py (RGB565 high byte first [+A])"""
    use_alpha = img.mode == 'RGBA'
    w, h = img.size
    name = f'NerdQX_{screen}'
    px = img.load()
    vals = []
    for y in range(h):
        for x in range(w):
            p = px[x, y]
            r, g, b = p[0], p[1], p[2]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            vals.append(v >> 8)
            vals.append(v & 0xFF)
            if use_alpha:
                vals.append(p[3])
    out = os.path.join(THEME, f'ui_img_{screen}_png.c')
    with open(out, 'w') as f:
        f.write('#include "lvgl.h"\n\n#ifndef LV_ATTRIBUTE_MEM_ALIGN\n    #define LV_ATTRIBUTE_MEM_ALIGN\n#endif\n\n')
        f.write(f'// IMAGE DATA: hcukos/{screen}.png (hcukOS brand colours, generated by tools/hcukos/make_lcd_theme.py)\n')
        f.write(f'const LV_ATTRIBUTE_MEM_ALIGN uint8_t ui_img_{name}_png_data[] = {{\n')
        for i in range(0, len(vals), 16):
            f.write('    ' + ''.join(f'0x{v:02X}, ' for v in vals[i:i + 16]) + '\n')
        f.write('\n};\n\n')
        f.write(f'const lv_img_dsc_t ui_img_{name}_png = {{\n')
        f.write('    .header.always_zero = 0,\n')
        f.write(f'    .header.w = {w},\n    .header.h = {h},\n')
        f.write(f'    .data_size = sizeof(ui_img_{name}_png_data),\n')
        f.write(f'    .header.cf = {"LV_IMG_CF_TRUE_COLOR_ALPHA" if use_alpha else "LV_IMG_CF_TRUE_COLOR"},\n')
        f.write(f'    .data = ui_img_{name}_png_data\n}};\n')
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    splash = brand_splash()
    splash.save(os.path.join(OUT, 'initscreen2.png'))
    write_c(splash, 'initscreen2')
    # raw RGB565-BE of the default splash (same format as a web upload) for tests / restore
    with open(os.path.join(OUT, 'initscreen2.rgb565be'), 'wb') as f:
        px = splash.load()
        for y in range(170):
            for x in range(320):
                r, g, b = px[x, y]
                v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                f.write(bytes([v >> 8, v & 0xFF]))
    for screen in ['splashscreen2', 'miningscreen2', 'settingsscreen', 'btcscreen', 'globalStats', 'portalscreen']:
        img = recolor(os.path.join(RAW, f'{screen}.png'))
        img.save(os.path.join(OUT, f'{screen}.png'))
        write_c(img, screen)
        print('wrote', screen)


if __name__ == '__main__':
    main()
