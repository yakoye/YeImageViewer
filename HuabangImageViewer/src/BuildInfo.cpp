#include "BuildInfo.h"

#if __has_include("BuildStamp.generated.h")
#include "BuildStamp.generated.h"
#endif

#ifndef HUABANG_IMAGEVIEWER_BUILD_COMMIT
#ifdef HUABANG_IMAGEVIEWER_GIT_COMMIT
#define HUABANG_IMAGEVIEWER_BUILD_COMMIT HUABANG_IMAGEVIEWER_GIT_COMMIT
#else
#define HUABANG_IMAGEVIEWER_BUILD_COMMIT "unknown"
#endif
#endif

#ifndef HUABANG_IMAGEVIEWER_BUILD_TIME
#define HUABANG_IMAGEVIEWER_BUILD_TIME __DATE__ " " __TIME__
#endif

namespace BuildInfo {

const char* commitId() { return HUABANG_IMAGEVIEWER_BUILD_COMMIT; }
const char* buildTime() { return HUABANG_IMAGEVIEWER_BUILD_TIME; }

}
