"""把白底的 logo 原稿抠成透明底 PNG（huabang-icon.png 的来源）。

    python scripts/cutout-white-logo.py <白底原稿> [输出，默认 huabang-icon.png]

做法（白底是已知的纯白，所以能按「前景色与白色的混合」逐像素反解）：
  1. 粗分：离白色越远越不透明，得到粗 alpha；
  2. 取「干净内部」：粗 alpha 过半、再往里缩 2 像素的区域，这里的颜色没有混白；
  3. 把内部颜色一圈圈向外渗，给边缘每个像素找到它本来的前景色 F；
  4. 边缘像素按 C = a·F + (1-a)·白 用最小二乘解出真正的 a，颜色取 F。
这样边缘既不会留白边（颜色是纯前景色），也不会生硬（a 来自真实的混合比例），
细尖端也一样处理，不会出现白点。
"""
import sys, os
import numpy as np
import cv2
from PIL import Image

src = sys.argv[1]
dst = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'huabang-icon.png')

C = np.asarray(Image.open(src).convert('RGB')).astype(np.float32) / 255
dist = 1 - C.min(axis=2)                        # 离纯白的距离
rough = np.clip((dist - 0.03) / 0.25, 0, 1)
# 内部还得「本身就不发白」：两块形状之间的白缝收窄成一根头发丝时，缝里的像素四面都是颜色，
# 只靠往里缩会被当成内部，结果留下一道发白的细线。要求粗 alpha 接近 1，这些像素就交给第 4 步按混合比例解。
# 白缝尖上还有一种「一半粉一半白」的像素：颜色够浓、过得了上面的门槛，却明显比四周亮。
# 比 5×5 邻域的中值亮出一截的也不算内部。
lum = (C @ np.array([0.299, 0.587, 0.114], np.float32) * 255).astype(np.uint8)
brighter = lum.astype(np.int16) - cv2.medianBlur(lum, 5).astype(np.int16) > 14
inner = (cv2.erode((rough > 0.5).astype(np.uint8), np.ones((5, 5), np.uint8)) > 0) & (rough > 0.98) & ~brighter
candidate = dist > 0.015                         # 可能带一点前景的像素

F = C.copy(); filled = inner.copy(); k = np.ones((3, 3), np.uint8)
for _ in range(64):
    grown = cv2.dilate(filled.astype(np.uint8), k) > 0
    ring = grown & ~filled
    if not ring.any() or not (candidate & ~filled).any():
        break
    acc = np.zeros_like(C); cnt = np.zeros(C.shape[:2], np.float32)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            acc += np.roll(np.roll(F * filled[..., None], dy, 0), dx, 1)
            cnt += np.roll(np.roll(filled, dy, 0), dx, 1)
    F[ring] = acc[ring] / np.maximum(cnt[ring], 1)[:, None]
    filled = grown

# C = a·F + (1-a)·1  →  1-C = a·(1-F)  →  a = Σ(1-C)(1-F) / Σ(1-F)²
oneC, oneF = 1 - C, 1 - F
alpha = np.clip((oneC * oneF).sum(2) / np.maximum((oneF * oneF).sum(2), 1e-4), 0, 1)
alpha[inner] = 1
alpha[~candidate] = 0
rgb = np.where(inner[..., None], C, F)
out = np.dstack([rgb, alpha])
Image.fromarray((out * 255 + 0.5).clip(0, 255).astype(np.uint8), 'RGBA').save(dst)
print('written', dst, 'edge pixels', int((candidate & ~inner).sum()))
