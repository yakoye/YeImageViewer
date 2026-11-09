# 看图策略回归素材与入口

`scripts/test-viewing-regressions.ps1 -ViewPolicyOnly` 在独立临时目录生成 1200×900、800×1200、40×30 等 PNG，复制被测 EXE 和依赖，使用独立配置。不得直接修改用户原图或开发目录配置。

窗口专项通过真实设置页设置选项、窗口消息切换与实际鼠标点击镜像按钮，检查显示倍率、变换状态、跨重启记录和图片字节不变。截图保存到 `artifacts/viewing-regression`；`-KeepEvidence` 保留临时程序、素材和配置。

旋转／镜像像素正确性由已有 `test/image-tools` 非对称素材及生产 `--transform-render-selftest` 覆盖；新增同图重新初始化与三种记忆模式检查。16 种旋转与镜像组合的配置往返、旧配置增量升级由单元测试覆盖。

`runTests.ps1` 登记上述窗口专项，不能仅以核心或离屏通过代表完整验收。
