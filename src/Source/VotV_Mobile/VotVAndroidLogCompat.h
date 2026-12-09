#pragma once

// iOS port: Android-port code logs through __android_log_print in Shipping builds.
// Off Android, route those calls to the platform's low-level debug output so the shared code compiles unchanged.
#if !PLATFORM_ANDROID

#include "CoreMinimal.h"
#include <cstdarg>
#include <cstdio>

#ifndef ANDROID_LOG_DEBUG
#define ANDROID_LOG_DEBUG 3
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_WARN 5
#define ANDROID_LOG_ERROR 6
#endif

inline int VotVAndroidLogPrint(int Priority, const char* Tag, const char* Format, ...)
{
	char Buffer[2048];
	va_list Args;
	va_start(Args, Format);
	vsnprintf(Buffer, sizeof(Buffer), Format, Args);
	va_end(Args);
	FPlatformMisc::LowLevelOutputDebugStringf(TEXT("[%s] %s\n"), UTF8_TO_TCHAR(Tag ? Tag : ""), UTF8_TO_TCHAR(Buffer));
	return 0;
}

#define __android_log_print VotVAndroidLogPrint

#endif
