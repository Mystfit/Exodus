#ifndef __FILEHANDLE_H__
#define __FILEHANDLE_H__
#include "WindowsSupport/WindowsSupport.pkg"
#include <string>
#ifdef EXODUS_NO_WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace Stream {

// Provides unbuffered access to a file, using the native functions of the operating system. The handle isn't closed by the
// destructor.
class FileHandle
{
public:
	// Enumerations
	enum class Disposition
	{
		OpenExisting,
		OpenAlways,
		CreateAlways,
		CreateNew,
		TruncateExisting
	};
	enum class SeekOrigin
	{
		Begin,
		Current
	};

public:
	// File binding
	inline bool Open(const std::wstring& filename, bool readAccess, bool writeAccess, Disposition disposition);
	inline void Close();

	// Data transfer. Reading past the end of the file is successful, but it returns less data than was requested.
	inline bool Read(void* data, unsigned int bytesToRead, unsigned int& bytesRead) const;
	inline bool Write(const void* data, unsigned int bytesToWrite, unsigned int& bytesWritten) const;

	// File position
	inline bool Seek(long long offset, SeekOrigin origin) const;
	inline bool GetPosition(unsigned long long& position) const;
	inline bool GetSize(unsigned long long& size) const;

private:
#ifndef EXODUS_NO_WIN32
	HANDLE _handle = INVALID_HANDLE_VALUE;
#else
	int _handle = -1;
#endif
};

} // Close namespace Stream
#include "FileHandle.inl"
#endif
