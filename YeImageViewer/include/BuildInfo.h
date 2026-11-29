#pragma once

// 构建标识：提交号前 7 位和编译时间，关于页的版本号旁边显示，打包和归档目录也用它命名。
//
// 两样都由 buildRelease.ps1 每次构建写进 include/BuildStamp.generated.h（不进仓库），
// 只有 src/BuildInfo.cpp 包含它——编译时间每次都变，放在头文件里会让所有包含者都重编。
// 不走 buildRelease.ps1 直接用 VS 编译时，退回编译器的 __DATE__ __TIME__ 和 unknown。
namespace BuildInfo {

const char* commitId();   // 提交号前 7 位，例如 "b528687"
const char* buildTime();  // 例如 "2026-11-28 22:31"

}
