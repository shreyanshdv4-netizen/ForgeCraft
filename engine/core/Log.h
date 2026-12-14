// Forge Engine - logging.
#pragma once
#ifdef __ANDROID__
#include <android/log.h>
#define FLOGI(...) __android_log_print(ANDROID_LOG_INFO, "ForgeCraft", __VA_ARGS__)
#define FLOGW(...) __android_log_print(ANDROID_LOG_WARN, "ForgeCraft", __VA_ARGS__)
#define FLOGE(...) __android_log_print(ANDROID_LOG_ERROR, "ForgeCraft", __VA_ARGS__)
#else
#include <cstdio>
#define FLOGI(...) do { std::fprintf(stdout, "[I] " __VA_ARGS__); std::fprintf(stdout, "\n"); } while (0)
#define FLOGW(...) do { std::fprintf(stderr, "[W] " __VA_ARGS__); std::fprintf(stderr, "\n"); } while (0)
#define FLOGE(...) do { std::fprintf(stderr, "[E] " __VA_ARGS__); std::fprintf(stderr, "\n"); } while (0)
#endif
