<p align="center">
  <img src="ico.png" alt="Huabang ImageViewer" width="100">
</p>

<h1 align="center">Huabang ImageViewer</h1>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue" alt="License"></a>
  <img src="https://img.shields.io/badge/OS-Windows%2010%2F11%2064--bit-00adef" alt="Platform">
</p>

<p align="center"><a href="README.md">中文</a> | English</p>

**Huabang ImageViewer** is a minimal, fast native Windows image viewer. It supports common still images, animations, RAW files, iOS Live Photos, and Android Motion Photos, together with EXIF display, printing, simple editing, and file associations.

> **About the name**: Huabang (花棒, *Hedysarum scoparium*) is a sand-dwelling desert shrub from the author's hometown — drought-hardy, deep-rooted, with purple-red flowers. The viewer is named after it.
> In Mongolian it has a beautiful name, 达蓝海丽斯 (written in Chinese as "Dalanhailisi"), meaning "seventy-seven layers of bark": to withstand the desert's ultraviolet light and avoid being scorched, the shrub sheds its bark layer after layer, and it can live for more than 70 years.
> This project was **formerly named YeImageViewer**; it was renamed to Huabang ImageViewer in v1.41.0 and now lives at https://github.com/yakoye/Huabang-ImageViewer .
> Upgrading needs no extra steps: put the new `huabang-imageviewer.exe` in the old folder and run it — your old `YeImageViewer.db` settings, color history, and file associations carry over automatically.

Current version: **v1.41.0** · [Changelog](CHANGELOG.md)

This project is based on [JarkViewer](https://github.com/jark006/JarkViewer) and is licensed under GNU GPL v3. Thanks to upstream author JARK006 and all contributors.

![Preview](preview.png)

> Immersive view with the full information panel. The sample photo comes from [raw.pixls.us](https://raw.pixls.us/) (CC0 public domain), shot on a Nikon COOLPIX P1000.

<p align="center"><img src="docs/screenshots/settings-about-en.png" alt="Settings › About" width="720"></p>

> The settings window (redesigned in v1.41.0): categories and search on the left, one continuous page on the right — shown here on the About page.

## Controls

1. Switch images: use the bottom toolbar, or press `Left` / `Right`
2. Zoom: use the unmodified mouse wheel, or press `Up` / `Down`
3. Rotate: use the bottom-right toolbar, or press `Q` / `E`
4. Pan: use `Ctrl + mouse wheel` vertically and `Shift + mouse wheel` horizontally, drag with the mouse, or press `W` / `A` / `S` / `D`
5. Image information: click the mouse wheel, or press `Tab` / `I`
6. Fullscreen: double-click, or press `F` / `F11`
7. Copy image: `Ctrl + C`; copy the original file (paste it into Explorer, ChatGPT, chat apps…): `Ctrl + Shift + C`, or Copy › Copy file in the context menu
8. Print image: use the context menu, or press `Ctrl + P`; adjust color mode, brightness/contrast, rotation, paper orientation and size (fit / fill / custom percentage)
9. Settings: use the bottom-right toolbar, or press `F1`
10. Browse frames: use the top controls, or press `J` / `K` / `L`
11. Split an animation into frames: `Ctrl + S`

Every keyboard shortcut and wheel action can be reassigned on the Settings “Shortcuts” tab. Single-image view and continuous reading keep their own three wheel actions: in single-image view the wheel zooms by default and Ctrl+wheel pans vertically; in continuous reading the wheel scrolls along the reading direction, Ctrl+wheel zooms, and Shift+wheel pans across it. Changes are stored in the existing 4096-byte settings file and survive restarts.

Opening an image now starts in a borderless immersive preview covering the current monitor work area. A per-pixel-alpha black layer at roughly 60% opacity keeps the desktop visible while the image itself stays opaque; Windows frosted glass is not used. After returning to the framed window, the area outside the image switches to opaque `#7F7F7F` middle gray and remains stable when resized. Small images use logical 100% at the current DPI. Landscape images are capped at 90% of the work-area width and 82.5% of its height; portrait images shrink only when their width exceeds 90%, and may be panned vertically when taller than the viewport.
Clicking the background outside the image or pressing `Esc` returns to a framed window sized for the image currently visible at the moment presentation ends, capped at 90% of the monitor work area. If another image is selected while immersive, that image determines the restored frame. Once framed, browsing previous or next images keeps the frame fixed while each image retains its own preview zoom. Rotation is remembered per image path.
“Remember Last Monitor” is enabled by default; if that monitor is disconnected, the window falls back to the primary display.

## Format support

- Still: `apng avif avifs blp bmp dds dib exr gif hdr heic heif ico icon jfif jp2 jpe jpeg jpg jxl jxr lep livp pbm pcx pfm pgm pic png pnm ppm psb psd psdt pxm qoi ras sr svg tga tif tiff webm webp wp2`
- Animated: `gif webp png apng jxl avif`
- Video (decoded only when opened directly, as an animation of the first frames; never listed while paging through a folder): `3gp avi evo flv m2ts m4v mkv mov mp4 mts mxf ts vob wmv`
- Live: LivePhoto, MicroVideo, and MotionPhoto in `livp`, `jpg`, `heic`, or `heif` files, including the audio recorded with the clip (autoplay is muted by default; hover the LIVE badge to replay with sound)
- RAW: `3fr ari arw bay cap cr2 cr3 crw dcr dcs dng drf eip erf fff gpr iiq k25 kdc mdc mef mos mrw nef nrw orf pef ptx r3d raf raw rw2 rwl rwz sr2 srf srw x3f`

## Build and local install

The build requires Windows x64, Visual Studio 2026 Build Tools, MSVC v145, and the project's static libraries.

```powershell
.\buildRelease.ps1
.\installLocal.ps1
.\packageRelease.ps1 -SkipBuild
```

Build outputs are written to `x64/Release`.

**This is a portable application — there is nothing to install.** Copy `huabang-imageviewer.exe` anywhere and double-click it. Plain viewing never touches the registry. Settings live in `huabang-imageviewer.db` next to the exe: the first 4096 bytes hold the compatible settings block, and the text after it stores copy/move targets, external editors, rotation and reading records. "Associate now" only registers the viewer as an Open-with choice; on Windows 10/11 the default app must still be confirmed in Windows Settings. Before removing the viewer, undo the format registrations, any default-app choices, and the shortcuts and thumbnail registration created by the convenience script — deleting the folder alone does not remove those registrations. `HuabangThumbnailProvider.dll` is optional.

`installLocal.ps1` is an optional convenience script: it copies the runtime to `%LOCALAPPDATA%\Programs\Huabang-ImageViewer`, registers the per-user thumbnail provider, and creates Start-menu and desktop shortcuts. It does not change default image-file applications. Skipping it changes nothing about how the viewer works.

`packageRelease.ps1` produces three artifacts, each held under the 25 MiB download budget:

| Artifact | Size | Use |
| --- | --- | --- |
| `huabang-imageviewer.exe` | ~27 MiB | Just want to view images — download this alone |
| `...-portable.zip` | ~15 MiB | Opens in Explorer without extra software; includes the thumbnail DLL |
| `...-portable.7z` | ~8 MiB | Smallest; needs 7-Zip |

There is no longer a one-click installer. It was built from a 7-Zip SFX module whose version info reads `7z Setup SFX small`, so the Windows Program Compatibility Assistant classified it as an installer; because it never wrote an uninstall entry, **every run ended with a "This program might not have installed correctly" dialog**. The viewer is a portable single file to begin with, so the installer bought nothing worth that dialog.

This repository started as a shallow clone of JarkViewer. To prepare the upstream source again, keep the shallow-clone recommendation:

```sh
git clone git@github.com:jark006/JarkViewer.git --depth=50
```

Upstream static libraries are available from [JarkViewer static_lib](https://github.com/jark006/JarkViewer/releases/tag/static_lib), but its `avif.lib` and `heif.lib` cannot be used as-is:
a viewer only decodes, so this repository drops the AV1 (aom) and HEVC (x265) encoders and no longer links `x265-static.lib`.
Rebuild those two libraries once before building (this is where the 4.9 MiB size difference comes from):

```powershell
.\scripts\build-thirdparty-slim.ps1 -Install   # libavif / libheif, encoders dropped
.\scripts\build-opencv-slim.ps1 -Install       # opencv_world, IPP and unused modules dropped
```

Additional upstream implementation notes are available on [DeepWiki](https://deepwiki.com/jark006/JarkViewer) and [Zread](https://zread.ai/jark006/JarkViewer).

## Compatibility

- Supports 64-bit Windows 10 and Windows 11.
- Does not support 32-bit Windows or Windows 7 and earlier.

## License

This project is open source under GPL-3.0. See [LICENSE](LICENSE).
