// Compile-time label and request range for the supported machine.
// The CPU driver independently validates the hardware and each request.
#ifndef LAB_PROFILE_H
#define LAB_PROFILE_H
#ifdef NATIVE_PORTABLE
#define PLATFORM_MODEL "NativeOS"
#define PLATFORM_PROCESSOR "x86-64"
#define PLATFORM_WALLPAPER L"\\EFI\\NativeOS\\Alpine.bgrx"
#else
#define PLATFORM_MODEL "Dell OptiPlex 3050"
#define PLATFORM_PROCESSOR "Intel Core i5-6500T"
#define PLATFORM_WALLPAPER L"\\EFI\\OptiPlexLab\\Alpine.bgrx"
#endif
#define PLATFORM_FREQ_MIN 800
#define PLATFORM_FREQ_MAX 3100
#define PLATFORM_FREQ_STEP 100
#define PROFILE_TEXT_(n) #n
#define PROFILE_TEXT(n) PROFILE_TEXT_(n)
#endif
