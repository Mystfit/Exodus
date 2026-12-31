namespace Stream {

#ifndef EXODUS_NO_WIN32
//----------------------------------------------------------------------------------------------------------------------
// File binding
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Open(const std::wstring& filename, bool readAccess, bool writeAccess, Disposition disposition)
{
	DWORD desiredAccess = (readAccess? GENERIC_READ: 0) | (writeAccess? GENERIC_WRITE: 0);
	DWORD shareMode = writeAccess? 0: FILE_SHARE_READ;
	DWORD creationDisposition = OPEN_EXISTING;
	switch (disposition)
	{
	case Disposition::OpenExisting:
		creationDisposition = OPEN_EXISTING;
		break;
	case Disposition::OpenAlways:
		creationDisposition = OPEN_ALWAYS;
		break;
	case Disposition::CreateAlways:
		creationDisposition = CREATE_ALWAYS;
		break;
	case Disposition::CreateNew:
		creationDisposition = CREATE_NEW;
		break;
	case Disposition::TruncateExisting:
		creationDisposition = TRUNCATE_EXISTING;
		break;
	}
	_handle = CreateFile(filename.c_str(), desiredAccess, shareMode, NULL, creationDisposition, 0, NULL);
	return (_handle != INVALID_HANDLE_VALUE);
}

//----------------------------------------------------------------------------------------------------------------------
void FileHandle::Close()
{
	CloseHandle(_handle);
	_handle = INVALID_HANDLE_VALUE;
}

//----------------------------------------------------------------------------------------------------------------------
// Data transfer
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Read(void* data, unsigned int bytesToRead, unsigned int& bytesRead) const
{
	DWORD bytesReadAsDWORD = 0;
	BOOL readFileReturn = ReadFile(_handle, data, (DWORD)bytesToRead, &bytesReadAsDWORD, NULL);
	bytesRead = (unsigned int)bytesReadAsDWORD;
	return (readFileReturn != 0);
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Write(const void* data, unsigned int bytesToWrite, unsigned int& bytesWritten) const
{
	DWORD bytesWrittenAsDWORD = 0;
	BOOL writeFileReturn = WriteFile(_handle, data, (DWORD)bytesToWrite, &bytesWrittenAsDWORD, NULL);
	bytesWritten = (unsigned int)bytesWrittenAsDWORD;
	return (writeFileReturn != 0);
}

//----------------------------------------------------------------------------------------------------------------------
// File position
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Seek(long long offset, SeekOrigin origin) const
{
	LARGE_INTEGER filePointer;
	filePointer.QuadPart = (LONGLONG)offset;
	return (SetFilePointerEx(_handle, filePointer, NULL, (origin == SeekOrigin::Begin)? FILE_BEGIN: FILE_CURRENT) != 0);
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::GetPosition(unsigned long long& position) const
{
	LARGE_INTEGER dummyFilePointer;
	dummyFilePointer.QuadPart = 0;
	LARGE_INTEGER currentFilePointer;
	if (SetFilePointerEx(_handle, dummyFilePointer, &currentFilePointer, FILE_CURRENT) == 0)
	{
		return false;
	}
	position = (unsigned long long)currentFilePointer.QuadPart;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::GetSize(unsigned long long& size) const
{
	LARGE_INTEGER fileSize;
	if (GetFileSizeEx(_handle, &fileSize) == 0)
	{
		return false;
	}
	size = (unsigned long long)fileSize.QuadPart;
	return true;
}
#else
//----------------------------------------------------------------------------------------------------------------------
// File binding
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Open(const std::wstring& filename, bool readAccess, bool writeAccess, Disposition disposition)
{
	int flags = O_CLOEXEC | ((readAccess && writeAccess)? O_RDWR: (writeAccess? O_WRONLY: O_RDONLY));
	switch (disposition)
	{
	case Disposition::OpenExisting:
		break;
	case Disposition::OpenAlways:
		flags |= O_CREAT;
		break;
	case Disposition::CreateAlways:
		flags |= O_CREAT | O_TRUNC;
		break;
	case Disposition::CreateNew:
		flags |= O_CREAT | O_EXCL;
		break;
	case Disposition::TruncateExisting:
		flags |= O_TRUNC;
		break;
	}
	_handle = open(PathGetNativePath(filename).c_str(), flags, 0666);
	if (_handle < 0)
	{
		return false;
	}

	// A folder can be opened for reading, but it isn't a file.
	struct stat fileInfo;
	if ((fstat(_handle, &fileInfo) != 0) || S_ISDIR(fileInfo.st_mode))
	{
		Close();
		return false;
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void FileHandle::Close()
{
	close(_handle);
	_handle = -1;
}

//----------------------------------------------------------------------------------------------------------------------
// Data transfer
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Read(void* data, unsigned int bytesToRead, unsigned int& bytesRead) const
{
	bytesRead = 0;
	while (bytesRead < bytesToRead)
	{
		ssize_t result = read(_handle, (unsigned char*)data + bytesRead, bytesToRead - bytesRead);
		if (result == 0)
		{
			break;
		}
		if (result > 0)
		{
			bytesRead += (unsigned int)result;
		}
		else if (errno != EINTR)
		{
			return false;
		}
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Write(const void* data, unsigned int bytesToWrite, unsigned int& bytesWritten) const
{
	bytesWritten = 0;
	while (bytesWritten < bytesToWrite)
	{
		ssize_t result = write(_handle, (const unsigned char*)data + bytesWritten, bytesToWrite - bytesWritten);
		if (result >= 0)
		{
			bytesWritten += (unsigned int)result;
		}
		else if (errno != EINTR)
		{
			return false;
		}
	}
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
// File position
//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::Seek(long long offset, SeekOrigin origin) const
{
	return (lseek(_handle, (off_t)offset, (origin == SeekOrigin::Begin)? SEEK_SET: SEEK_CUR) >= 0);
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::GetPosition(unsigned long long& position) const
{
	off_t result = lseek(_handle, 0, SEEK_CUR);
	if (result < 0)
	{
		return false;
	}
	position = (unsigned long long)result;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool FileHandle::GetSize(unsigned long long& size) const
{
	struct stat fileInfo;
	if (fstat(_handle, &fileInfo) != 0)
	{
		return false;
	}
	size = (unsigned long long)fileInfo.st_size;
	return true;
}
#endif

} // Close namespace Stream
