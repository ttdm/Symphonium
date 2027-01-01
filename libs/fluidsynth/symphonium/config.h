/* Configuration of the FluidSynth embedded in Symphonium: only the synthesizer, without
 * any audio or MIDI driver nor any external library. It replaces the file that CMake
 * generates, and is the same on the 3 systems. */
#ifndef CONFIG_H
#define CONFIG_H

/* Keep the warnings of our own code readable */
#ifdef __GNUC__
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wunknown-warning-option"
#endif
#pragma GCC diagnostic ignored "-Wpragmas"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#ifdef __cplusplus
#pragma GCC diagnostic ignored "-Wdeprecated-enum-float-conversion"
#endif
#endif

#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H 1
#define HAVE_MATH_H 1
#define HAVE_SIGNAL_H 1
#define HAVE_STDARG_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define STDC_HEADERS 1

#ifdef _WIN32
#define HAVE_IO_H 1
#define HAVE_WINDOWS_H 1
#else
#define HAVE_PTHREAD_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_MMAN_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_UNISTD_H 1
#endif

#define HAVE_SINF 1
#define HAVE_COSF 1
#define HAVE_FABSF 1
#define HAVE_POWF 1
#define HAVE_SQRTF 1
#define HAVE_LOGF 1
#define HAVE_SOCKLEN_T 1
#define SUPPORTS_VLA 1

/* Threads and files from the standard library of C++ */
#define OSAL_cpp11 1
#define HAVE_CXX_FILESYSTEM 1

/* Compressed banks (.sf3): decoded by libs/stb instead of libsndfile */
#define STB_VORBIS_SUPPORT 1

#define PACKAGE "fluidsynth"
#define DEFAULT_SOUNDFONT ""

#endif
