// 独立指定颜色与图层结构；保存合成像素由手算给出，不调用合成器。
use photocraft_psd::{BlendMode, GroupSpec, LayerSpec, MaskSpec, PixelData, PsdBuilder, Rect};
fn layer(name: &str, rgba: [u8; 4]) -> LayerSpec {
    LayerSpec::new(name, 0, 0, 2, 2, PixelData::Rgba8(rgba.repeat(4)))
}
fn main() -> Result<(), Box<dyn std::error::Error>> {
    let target = std::env::args().nth(1).ok_or("需要输出路径")?;
    let mut b = PsdBuilder::new(2, 2);
    b.push_layer(layer("Blue", [0, 0, 255, 255]));
    let mut group = GroupSpec::new("Outer");
    group.blend_mode = BlendMode::Normal;
    group.opacity = 128;
    b.begin_group(group);
    let mut base = layer("Masked green", [0, 255, 0, 255]);
    base.mask = Some(MaskSpec { rect: Rect::from_xywh(0, 0, 2, 2),
        data: vec![0, 255, 128, 255], default_color: 255, disabled: false });
    b.push_layer(base);
    let mut clip = layer("Clipped multiply red", [255, 0, 0, 255]);
    clip.clipping = true;
    clip.blend_mode = BlendMode::Multiply;
    b.push_layer(clip);
    let mut nested = GroupSpec::new("Nested");
    nested.blend_mode = BlendMode::Normal;
    b.begin_group(nested);
    let mut overlay = layer("White overlay", [255, 255, 255, 255]);
    overlay.opacity = 128;
    b.push_layer(overlay);
    b.end_group()?;
    b.end_group()?;
    b.composite(PixelData::Rgba8(vec![64,64,255,255, 64,64,191,255,
        64,64,223,255, 64,64,191,255]));
    std::fs::write(target, b.to_bytes()?)?;
    Ok(())
}
