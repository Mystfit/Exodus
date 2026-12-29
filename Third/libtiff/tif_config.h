#ifndef _TIF_CONFIG_H_
#define _TIF_CONFIG_H_

// Private build settings for libtiff under Visual Studio. The libtiff release archive no longer supplies a prepared
// version of this file for Windows.
#include "tiffconf.h"

#define HAVE_ASSERT_H 1
#define HAVE_FCNTL_H 1
#define HAVE_IO_H 1
#define HAVE_SETMODE 1
#define HAVE_SYS_TYPES_H 1
#define USE_WIN32_FILEIO 1
#define WORDS_BIGENDIAN 0

// Default values from the libtiff build scripts
#define STRIP_SIZE_DEFAULT 8192
#define TIFF_MAX_DIR_COUNT 1048576

#define TIFF_SIZE_FORMAT "zu"
#ifdef _WIN64
#define SIZEOF_SIZE_T 8
#define TIFF_SSIZE_FORMAT PRId64
#else
#define SIZEOF_SIZE_T 4
#define TIFF_SSIZE_FORMAT PRId32
#endif

#endif
