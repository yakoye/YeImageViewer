# 轻工具最小复现夹具

由单元测试程序 `--generate-tools-fixtures test/image-tools` 生成，生成器在 `HuabangImageViewerTests/ImageToolsTests.h`。

24 个小 PSD/PSB：8/16/32 位 × RAW/RLE/ZIP/ZIP预测 × PSD/PSB。单图层包含不透明红和半透明绿两个像素，中文名称“测试”、隐藏状态、不透明度128，以及负坐标。合成图独立存在；主解码器不依赖图层查看器。

orientation-alpha.png 为3×2非对称透明图，用于旋转/镜像方向、保存和源文件不变验证。均为合成数据，不包含用户图片或隐私。

two-layers.psd 包含两层，不同的红/绿顺序用于验证真实列表选择第二层时确实更新了预览。

`group-visibility.psd` 是 2×2 的嵌套分组显隐夹具，生成源码为
`tools/layer-backend/examples/visibility_fixture.rs`。从下到上：蓝底、128/255
不透明度的普通外组；组内为蒙版绿层、剪贴正片叠底红层，以及含半透明白层的嵌套组。
蒙版四个值为 0、255、128、255。RGBA 保存合成像素由手算给出：
`(64,64,255,255)`、`(64,64,191,255)`、`(64,64,223,255)`、`(64,64,191,255)`。
不含用户内容。`--psd-dock-selftest` 检查256组最终状态、加载中点击、恢复／关闭／连点抵消、原生通道及蒙版像素；`scripts/test-psd-visibility.ps1` 另测隔离副本的加载期显隐交付与源文件哈希。

`cmyk-quadrants.jpg`：1024×768 的 8 位 CMYK JPEG（无 ICC），四个象限依次是纯 C、纯 M、纯 Y、纯 K，用 Pillow 生成，不含用户内容。单元测试 `expectJpegPreview` 用它检查大 JPEG 缩小解码预览的 CMYK 转色（青、品红、黄、黑）。
