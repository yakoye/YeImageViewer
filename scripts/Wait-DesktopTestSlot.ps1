# 用户已明确本项目独占桌面。保留调用入口，兼容各测试脚本，不再扫描或等待其他会话。
function Wait-YeViewerDesktopTestSlot {
    param([int]$MaximumWaitSeconds=900,[int]$QuietSeconds=4)
}
