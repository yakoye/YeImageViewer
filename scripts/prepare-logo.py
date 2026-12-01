"""从维护者定稿的 logo 原图生成 huabang-icon.png（scripts/make-app-icons.py 的输入）。

logo 第三版（2026-12-01，维护者定稿）：眼睛上方一朵花棒——一片大旗瓣 + 两侧两片翼瓣 + 三颗白色花蕊，
原图 docs/brand/huabang-logo-v3-original.png，自带透明背景。

原图里眼白和虹膜高光是实心白色。放到深色背景上（深色任务栏、深色主题）会显出一个亮白的眼球，
高光里还有一圈生成图留下的双环。和上一版图标一样，把眼睛里的白色改成透明：
只处理眼睛所在的下半部（花蕊在上半部，不动），偏白的像素按「前景色与白色的混合」反解出透明度，
边缘不留白边，粉色眼睑本身不受影响。

    python scripts/prepare-logo.py
    python scripts/make-app-icons.py
"""
import os
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, 'docs', 'brand', 'huabang-logo-v3-original.png')
TARGET = os.path.join(ROOT, 'huabang-icon.png')

# 花蕊底端在第 630 行（50.2%），花蕊和上眼睑之间那条白缝在 633～640 行；从 50.3% 往下当眼睛处理，白缝也变透明
EYE_TOP_FRACTION = 0.503
# 比这更暗的像素（min(R,G,B) < 150）是眼睑、虹膜本身，不动
WHITE_FLOOR = 150
# 反解透明度时假定的「纯前景色」亮度下限：眼睑粉色 min 通道约 70
FOREGROUND_MIN = 70


def main():
    im = np.array(Image.open(SOURCE).convert('RGBA')).astype(np.float32)
    h, w, _ = im.shape
    rgb, alpha = im[..., :3], im[..., 3] / 255.0
    darkest = rgb.min(axis=2)
    rows = np.arange(h)[:, None].repeat(w, 1)
    eye_white = (rows > EYE_TOP_FRACTION * h) & (alpha > 0.5) & (darkest > WHITE_FLOOR)
    coverage = np.clip((255 - darkest) / (255 - FOREGROUND_MIN), 0, 1)
    # 几乎不带颜色的浅灰（高光里那圈双环、眼白上的阴影）直接全透明，不然深色底上会留一圈灰线
    neutral = eye_white & ((rgb.max(axis=2) - darkest) < 18) & (darkest > 200)
    coverage = np.where(neutral, 0, coverage)
    # 白色高光圆盘原本就落在透明区里，它那圈抗锯齿边是半透明的浅色；圆盘变透明后这圈也去掉，否则留一道细环
    fringe = (rows > EYE_TOP_FRACTION * h) & (alpha > 0) & (alpha <= 0.6) & (darkest > WHITE_FLOOR)
    alpha = np.where(fringe, 0, alpha)
    new_alpha = np.where(eye_white, np.minimum(alpha, coverage), alpha)
    with np.errstate(divide='ignore', invalid='ignore'):
        unmixed = (rgb - (1 - coverage[..., None]) * 255) / np.maximum(coverage[..., None], 1e-3)
    new_rgb = np.where(eye_white[..., None], np.clip(unmixed, 0, 255), rgb)
    out = np.dstack([new_rgb, new_alpha * 255]).round().astype(np.uint8)
    Image.fromarray(out, 'RGBA').save(TARGET, optimize=True)
    print(f'{TARGET} written ({int(eye_white.sum())} eye-white pixels made transparent)')


if __name__ == '__main__':
    main()
