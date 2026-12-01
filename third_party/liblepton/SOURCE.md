# 来源

上游：https://github.com/jark006/liblepton （JarkViewer 作者维护），提交 `8e140f7ba923f65dd1aea91692468f550c5bff6b`（tag v1.0）。

2026-12-01 从旧的 `YeImageViewer-build-deps\liblepton` 收进仓库保管，内容与上游该提交一致，未改动。
主程序链接的是 `HuabangImageViewer/lib/liblepton.lib` 与 `HuabangImageViewer/include/liblepton.h`，
这里只是源码备份：要重编时在本目录 `cargo build --release`（`.cargo/config.toml` 已设静态 CRT）。
