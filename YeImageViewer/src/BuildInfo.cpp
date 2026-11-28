#include "BuildInfo.h"

#if __has_include("BuildStamp.generated.h")
#include "BuildStamp.generated.h"
#endif

#ifndef YEIMAGEVIEWER_BUILD_COMMIT
#ifdef YEIMAGEVIEWER_GIT_COMMIT
#define YEIMAGEVIEWER_BUILD_COMMIT YEIMAGEVIEWER_GIT_COMMIT
#else
#define YEIMAGEVIEWER_BUILD_COMMIT "unknown"
#endif
#endif

#ifndef YEIMAGEVIEWER_BUILD_TIME
#define YEIMAGEVIEWER_BUILD_TIME __DATE__ " " __TIME__
#endif

namespace BuildInfo {

const char* commitId() { return YEIMAGEVIEWER_BUILD_COMMIT; }
const char* buildTime() { return YEIMAGEVIEWER_BUILD_TIME; }

}
