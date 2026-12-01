"""从 huabang-icon.png（维护者做的 logo 原图）生成程序图标和仓库里的几张品牌图。

logo 第三版（2026-12-01 维护者定稿：眼睛上方一朵花棒）原稿 docs/brand/huabang-logo-v3-original.png，自带透明背景；
huabang-icon.png 由 scripts/prepare-logo.py 从它生成（眼白和高光改成透明，深色背景上不出现亮白眼球）。
换 logo 时：覆盖原稿 → python scripts/prepare-logo.py → python scripts/make-app-icons.py。

    python scripts/make-app-icons.py

产出（覆盖写）：
  HuabangImageViewer/HuabangImageViewer.ico、HuabangImageViewer/small.ico、ico.ico
      —— 三份逐字节相同，9 个尺寸 16/24/32/36/48/64/96/128/256（单元测试 expectApplicationIcons 按这个顺序核对）
  ico.png        —— README 顶部的 512×512 logo
  SocialPreview.png —— GitHub 仓库卡片 1280×640

处理只有两步，不改画：
  1. 原图四周留白很多（logo 只占中间约 67%），按 logo 实际范围裁成正方形、四边各留 4%，小尺寸图标才不至于缩成一小团；
  2. 抠图留下的几乎全透明的零星像素（alpha < 16）清掉——放在纯黑底上会显出红色噪点。
缩放在预乘 alpha 下做，半透明边缘不会发黑。
"""
import io, os, struct
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, 'huabang-icon.png')
SIZES = [16, 24, 32, 36, 48, 64, 96, 128, 256]


def master():
    im = Image.open(SOURCE).convert('RGBA')
    r, g, b, a = im.split()
    a = a.point(lambda v: 0 if v < 16 else v)
    im = Image.merge('RGBA', (r, g, b, a))
    box = a.point(lambda v: 255 if v > 128 else 0).getbbox()
    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
    side = max(box[2] - box[0], box[3] - box[1]) * 1.08
    crop = im.crop((round(cx - side / 2), round(cy - side / 2), round(cx + side / 2), round(cy + side / 2)))
    return crop.resize((1024, 1024), Image.LANCZOS)


def scaled(im, size):
    out = im.convert('RGBa').resize((size, size), Image.LANCZOS).convert('RGBA')
    if size <= 32:  # 小尺寸轻微锐化，边缘不发糊
        out = out.filter(ImageFilter.UnsharpMask(radius=0.6, percent=60, threshold=0))
    return out


def bmp_entry(im):
    """32 位 BGRA DIB + AND 掩码，128 及以下用它（老 API 和资源管理器最稳）。"""
    w, h = im.size
    header = struct.pack('<IiiHHIIiiII', 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    px = im.load()
    rows = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            rows += bytes((b, g, r, a))
    mask_stride = ((w + 31) // 32) * 4
    mask = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(mask_stride)
        for x in range(w):
            if px[x, y][3] == 0:
                row[x // 8] |= 0x80 >> (x % 8)
        mask += row
    return header + bytes(rows) + bytes(mask)


def png_entry(im):
    buffer = io.BytesIO()
    im.save(buffer, 'PNG', optimize=True)
    return buffer.getvalue()


def write_ico(images, path):
    data = [png_entry(im) if im.width >= 256 else bmp_entry(im) for im in images]
    out = bytearray(struct.pack('<HHH', 0, 1, len(images)))
    offset = 6 + 16 * len(images)
    for im, blob in zip(images, data):
        w = 0 if im.width >= 256 else im.width
        out += struct.pack('<BBBBHHII', w, w, 0, 0, 1, 32, len(blob), offset)
        offset += len(blob)
    for blob in data:
        out += blob
    with open(path, 'wb') as f:
        f.write(out)


def font(names, size):
    for name in names:
        path = os.path.join(os.environ.get('WINDIR', r'C:\Windows'), 'Fonts', name)
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def social_preview(logo):
    w, h = 1280, 640
    bg = Image.new('RGB', (w, h))
    draw = ImageDraw.Draw(bg)
    for y in range(h):  # 深底，从左上的深紫到右下的深酒红，衬 logo 的粉橙
        t = y / h
        for x in range(0, w, 4):
            s = (x / w + t) / 2
            col = (int(30 + 26 * s), int(16 + 8 * s), int(48 + 14 * s))  # 深紫底，衬花棒的淡紫和玫粉
            draw.rectangle([x, y, x + 3, y], fill=col)
    glow = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([40, 60, 560, 580], fill=(200, 90, 200, 70))
    bg = Image.alpha_composite(bg.convert('RGBA'), glow.filter(ImageFilter.GaussianBlur(90)))
    bg.alpha_composite(scaled(logo, 420), (70, 110))
    draw = ImageDraw.Draw(bg)
    title = font(['segoeuib.ttf', 'msyhbd.ttc'], 92)
    zh = font(['msyhbd.ttc', 'msyh.ttc'], 46)
    en = font(['segoeui.ttf', 'msyh.ttc'], 32)
    draw.text((540, 200), 'Huabang', font=title, fill=(255, 255, 255))
    draw.text((540, 300), 'ImageViewer', font=title, fill=(236, 156, 214))
    draw.text((544, 432), '简约且飞快的看图软件', font=zh, fill=(246, 236, 250))
    draw.text((546, 500), 'A minimalist and lightning-fast image viewer', font=en, fill=(214, 200, 228))
    bg.convert('RGB').save(os.path.join(ROOT, 'SocialPreview.png'), optimize=True)


def main():
    logo = master()
    icons = [scaled(logo, s) for s in SIZES]
    for target in ['HuabangImageViewer/HuabangImageViewer.ico', 'HuabangImageViewer/small.ico', 'ico.ico']:
        write_ico(icons, os.path.join(ROOT, target))
    scaled(logo, 512).save(os.path.join(ROOT, 'ico.png'), optimize=True)
    social_preview(logo)
    print('icons, ico.png and SocialPreview.png written')


if __name__ == '__main__':
    main()
