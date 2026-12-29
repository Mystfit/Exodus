// Text conversion functions
//
// Exodus treats wchar_t as a UTF-16 code unit throughout, as it is on Windows, including where it reads and writes files. The
// type is larger on macOS, but text still needs to use the same encoding: a character outside the basic multilingual plane is
// always stored as a surrogate pair. These functions are the only place where text is converted to and from other encodings.
#ifndef __WIN32COMPAT_TEXT_H__
#define __WIN32COMPAT_TEXT_H__
#include <string>

std::string ToUTF8(const wchar_t* text, size_t length);
std::string ToUTF8(const wchar_t* text); // The text can be null
std::wstring FromUTF8(const char* text); // The text can be null
// Converts a path to a native UTF-8 path. Both forward and back slashes are accepted as path separators.
std::string ToNativePath(const wchar_t* path);

#endif
