namespace Stream {

//----------------------------------------------------------------------------------------------------------------------
// Enumerations
//----------------------------------------------------------------------------------------------------------------------
enum class File::OpenMode
{
	ReadOnly,
	WriteOnly,
	ReadAndWrite
};

//----------------------------------------------------------------------------------------------------------------------
enum class File::CreateMode
{
	Open,       // Open an existing file. Fails if the file doesn't exist.
	OpenAlways, // Open an existing file. If the file doesn't exist, create it.
	Create,     // Create a new file. Truncates the file if it exists.
	CreateNew,  // Create a new file. Fails if the file already exists.
	Overwrite   // The file must exist, and will be truncated.
};

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
File::File()
:_fileBuffer(0), _bufferSize(0), _fileOpen(false), _bufferInWriteMode(false)
{ }

//----------------------------------------------------------------------------------------------------------------------
File::File(TextEncoding textEncoding)
:Stream(textEncoding), _fileBuffer(0), _bufferSize(0), _fileOpen(false), _bufferInWriteMode(false)
{ }

//----------------------------------------------------------------------------------------------------------------------
File::File(TextEncoding textEncoding, NewLineEncoding newLineEncoding)
:Stream(textEncoding, newLineEncoding), _fileBuffer(0), _bufferSize(0), _fileOpen(false), _bufferInWriteMode(false)
{ }

//----------------------------------------------------------------------------------------------------------------------
File::File(TextEncoding textEncoding, NewLineEncoding newLineEncoding, ByteOrder byteOrder)
:Stream(textEncoding, newLineEncoding, byteOrder), _fileBuffer(0), _bufferSize(0), _fileOpen(false), _bufferInWriteMode(false)
{ }

//----------------------------------------------------------------------------------------------------------------------
// File binding
//----------------------------------------------------------------------------------------------------------------------
bool File::Open(const std::wstring& filename, OpenMode openMode, CreateMode createMode, SizeType bufferSize)
{
	// If a file handle is currently open, close it.
	if (IsOpen())
	{
		Close();
	}

	// Process the requested open mode
	bool readAccess;
	bool writeAccess;
	switch (openMode)
	{
	case OpenMode::ReadOnly:
		readAccess = true;
		writeAccess = false;
		break;
	case OpenMode::WriteOnly:
		readAccess = false;
		writeAccess = true;
		break;
	case OpenMode::ReadAndWrite:
		readAccess = true;
		writeAccess = true;
		break;
	default:
		return false;
	}

	// Process the requested creation mode
	FileHandle::Disposition disposition;
	switch (createMode)
	{
	case CreateMode::Open: // Open an existing file. Fails if the file doesn't exist.
		disposition = FileHandle::Disposition::OpenExisting;
		break;
	case CreateMode::OpenAlways: // Open an existing file. If the file doesn't exist, create it.
		disposition = FileHandle::Disposition::OpenAlways;
		break;
	case CreateMode::Create: // Create a new file. Truncates the file if it exists.
		disposition = FileHandle::Disposition::CreateAlways;
		break;
	case CreateMode::CreateNew: // Create a new file. Fails if the file already exists.
		disposition = FileHandle::Disposition::CreateNew;
		break;
	case CreateMode::Overwrite: // The file must exist, and will be truncated.
		disposition = FileHandle::Disposition::TruncateExisting;
		break;
	default:
		return false;
	}

	// Attempt to open the target file
	if (!_fileHandle.Open(filename, readAccess, writeAccess, disposition))
	{
		return false;
	}

	// Initialize the buffer for the file
	if (_bufferSize != bufferSize)
	{
		_bufferSize = bufferSize;
		delete[] _fileBuffer;
		_fileBuffer = new unsigned char[(size_t)_bufferSize];
	}
	_bufferPosOffset = _bufferSize;
	_bytesRemainingInBuffer = 0;
	_bufferInWriteMode = false;

	// Flag that a file is open, and return true.
	_fileOpen = true;
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void File::Close()
{
	if (_fileOpen)
	{
		// Ensure the write buffer is flushed to disk before closing
		EmptyDataBuffer();

		// Close the file
		_fileOpen = false;
		_fileHandle.Close();
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool File::IsOpen() const
{
	return _fileOpen;
}

//----------------------------------------------------------------------------------------------------------------------
// Internal read/write functions
//----------------------------------------------------------------------------------------------------------------------
bool File::ReadBinary(void* rawData, SizeType bytesToRead)
{
	// Ensure that a file is currently open
	if (!_fileOpen)
	{
		return false;
	}

	// Prepare to perform the read operation
	bool result = true;
	unsigned char* rawDataAsCharArray = (unsigned char*)rawData;

	// Read the data from the buffer. Note that profiling has found memcpy to be the most
	// efficient way of doing this kind of data transfer under all circumstances, being
	// roughly as efficient for a single byte transfer, and noticeably more efficient for
	// two bytes or more.
	SizeType bytesToReadFromBuffer = 0;
	if (!_bufferInWriteMode)
	{
		bytesToReadFromBuffer = (bytesToRead <= _bytesRemainingInBuffer)? bytesToRead: _bytesRemainingInBuffer;
	}
	memcpy((void*)rawDataAsCharArray, (void*)(_fileBuffer + _bufferPosOffset), (size_t)bytesToReadFromBuffer);
	_bufferPosOffset += bytesToReadFromBuffer;
	_bytesRemainingInBuffer -= bytesToReadFromBuffer;

	// Perform the read operation from the file
	SizeType bytesRemainingToRead = bytesToRead - bytesToReadFromBuffer;
	if (bytesRemainingToRead > 0)
	{
		// Empty the contents of the data buffer. If the buffer is in write mode, this will
		// cause the uncommitted contents to be flushed to disk. If the buffer is in read
		// mode, this won't do anything, since we've already advanced to the end of the
		// current read buffer in the step above.
		result &= EmptyDataBuffer();

		// If the size of the operation can fit within the data buffer, perform the
		// operation using the data buffer, otherwise perform the read operation
		// unbuffered.
		if (bytesRemainingToRead > _bufferSize)
		{
			// Perform the remainder of the read operation unbuffered
			result &= ReadBinaryUnbuffered((void*)(rawDataAsCharArray + bytesToReadFromBuffer), bytesRemainingToRead);
		}
		else
		{
			// Reload the data read buffer
			result &= PrepareDataBufferForReads();

			// If there's enough data in the read buffer to perform the read operation,
			// read the data out of the buffer, otherwise set the result to false.
			if (bytesRemainingToRead > _bytesRemainingInBuffer)
			{
				// There's not enough data remaining in the file to complete the read
				// operation. In case we read data out of the buffer before reloading the
				// buffer, we seek back to the file position we would have been up to in
				// the file before we cached this new read buffer block. This will allow
				// another read operation to follow this one, which will be performed from
				// the same file data location this attempted read operation was performed
				// from.
				_fileHandle.Seek(-((long long)bytesToReadFromBuffer), FileHandle::SeekOrigin::Current);

				// Since the read operation failed, set the result to false.
				result = false;
			}
			else
			{
				// Read the data from the buffer
				memcpy((void*)(rawDataAsCharArray + bytesToReadFromBuffer), (void*)(_fileBuffer + _bufferPosOffset), (size_t)bytesRemainingToRead);
				_bufferPosOffset += bytesRemainingToRead;
				_bytesRemainingInBuffer -= bytesRemainingToRead;
			}
		}
	}

	return result;
}

//----------------------------------------------------------------------------------------------------------------------
bool File::WriteBinary(const void* rawData, SizeType bytesToWrite)
{
	// Ensure that a file is currently open
	if (!_fileOpen)
	{
		return false;
	}

	// Perform the write operation to the file
	bool result = true;
	if (bytesToWrite > _bufferSize)
	{
		// If the size of the operation exceeds the maximum data buffer size for the file,
		// empty any current contents from the buffer, and perform the operation
		// unbuffered.
		result &= EmptyDataBuffer();
		result &= WriteBinaryUnbuffered(rawData, bytesToWrite);
	}
	else
	{
		// If the size of the operation can fit within the data buffer, perform the
		// operation using the data buffer.
		const unsigned char* rawDataAsCharArray = (const unsigned char*)rawData;

		// Write data to the buffer
		SizeType bytesToWriteToBuffer = 0;
		if (_bufferInWriteMode)
		{
			bytesToWriteToBuffer = (bytesToWrite <= _bytesRemainingInBuffer)? bytesToWrite: _bytesRemainingInBuffer;
		}
		memcpy((void*)(_fileBuffer + _bufferPosOffset), (const void*)rawDataAsCharArray, (size_t)bytesToWriteToBuffer);
		_bufferPosOffset += bytesToWriteToBuffer;
		_bytesRemainingInBuffer -= bytesToWriteToBuffer;

		// Reload the data buffer if necessary, and write any remaining data to be written
		// to the buffer.
		SizeType bytesRemainingToWrite = bytesToWrite - bytesToWriteToBuffer;
		if (bytesRemainingToWrite > 0)
		{
			// Set the data buffer to write mode
			result &= EmptyDataBuffer();
			result &= PrepareDataBufferForWrites();

			// Write the data to the buffer
			memcpy((void*)(_fileBuffer + _bufferPosOffset), (const void*)(rawDataAsCharArray + bytesToWriteToBuffer), (size_t)bytesRemainingToWrite);
			_bufferPosOffset += bytesRemainingToWrite;
			_bytesRemainingInBuffer -= bytesRemainingToWrite;
		}
	}

	return result;
}

//----------------------------------------------------------------------------------------------------------------------
bool File::ReadBinaryUnbuffered(void* rawData, SizeType bytesToRead)
{
	if (!_fileOpen)
	{
		return false;
	}

	unsigned int bytesRead = 0;
	bool readSucceeded = _fileHandle.Read(rawData, (unsigned int)bytesToRead, bytesRead);
	// If we only managed to read part of the requested data, restore the original stream
	// position, and return false.
	if ((bytesRead > 0) && (bytesRead != (unsigned int)bytesToRead))
	{
		SetStreamPos(GetStreamPos() - (SizeType)bytesRead);
		return false;
	}
	// Return true if the read was successful, and we read the same number of bytes that
	// were requested.
	return readSucceeded && (bytesRead == bytesToRead);
}

//----------------------------------------------------------------------------------------------------------------------
bool File::WriteBinaryUnbuffered(const void* rawData, SizeType bytesToWrite)
{
	if (!_fileOpen)
	{
		return false;
	}

	unsigned int bytesWritten = 0;
	bool writeSucceeded = _fileHandle.Write(rawData, (unsigned int)bytesToWrite, bytesWritten);
	// If we only managed to write part of the supplied data, restore the original stream
	// position, and return false.
	if ((bytesWritten > 0) && (bytesWritten != (unsigned int)bytesToWrite))
	{
		SetStreamPos(GetStreamPos() - (SizeType)bytesWritten);
		return false;
	}
	// Return true if the write was successful, and we wrote the same number of bytes that
	// were supplied.
	return writeSucceeded && (bytesWritten == bytesToWrite);
}

//----------------------------------------------------------------------------------------------------------------------
// Data buffer functions
//----------------------------------------------------------------------------------------------------------------------
bool File::EmptyDataBuffer()
{
	bool result = true;

	// Empty the contents of the data buffer
	if (_bufferInWriteMode)
	{
		// If the buffer contains written data, write the buffer contents to the file.
		if (_bufferPosOffset > 0)
		{
			result &= WriteBinaryUnbuffered((void*)_fileBuffer, _bufferPosOffset);
		}
	}
	else
	{
		// If the buffer contains unused cached read data, seek to the position in the file
		// that we're up to in the buffer.
		if (_bytesRemainingInBuffer > 0)
		{
			result &= _fileHandle.Seek(-((long long)_bytesRemainingInBuffer), FileHandle::SeekOrigin::Current);
		}
	}

	// Reset the buffer to an empty state
	_bufferInWriteMode = false;
	_bufferPosOffset = _bufferSize;
	_bytesRemainingInBuffer = 0;

	return result;
}

//----------------------------------------------------------------------------------------------------------------------
bool File::PrepareDataBufferForReads()
{
	// Set the data buffer to read mode
	_bufferInWriteMode = false;

	// If a data buffer has been specified, load a new page of data into the data buffer,
	// otherwise set the data buffer as empty.
	if (_bufferSize > 0)
	{
		// Read a new page into the data buffer. If there are not enough bytes remaining in
		// the file, the number returned in bytesRead will be less than the amount
		// requested in bytesToRead.
		unsigned int bytesToRead = (unsigned int)_bufferSize;
		unsigned int bytesRead = 0;
		bool readSucceeded = _fileHandle.Read((void*)_fileBuffer, bytesToRead, bytesRead);

		// If there was an error performing the read operation, we empty the buffer and
		// return false.
		if (!readSucceeded)
		{
			_bufferPosOffset = 0;
			_bytesRemainingInBuffer = 0;
			return false;
		}

		// Calculate the number of bytes remaining in the buffer. This handles the case
		// where there wasn't enough data remaining in the file to fill the buffer.
		SizeType bytesEmptyInBuffer = (SizeType)(bytesToRead - bytesRead);
		_bytesRemainingInBuffer = _bufferSize - bytesEmptyInBuffer;
	}
	else
	{
		_bytesRemainingInBuffer = 0;
	}

	// Reset the buffer position back to the start
	_bufferPosOffset = 0;

	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool File::PrepareDataBufferForWrites()
{
	// Set the data buffer to write mode
	_bufferInWriteMode = true;

	// Reset the buffer position back to the start
	_bufferPosOffset = 0;
	_bytesRemainingInBuffer = _bufferSize;

	return true;
}

} // Close namespace Stream
