//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
Timestamp::Timestamp(const std::tm& localTime)
{
	std::wstringstream dateStream;
	dateStream << (localTime.tm_year + 1900) << L'-' << (localTime.tm_mon + 1) << L'-' << localTime.tm_mday;
	_date = dateStream.str();

	std::wstringstream timeStream;
	timeStream << localTime.tm_hour << L':' << std::setw(2) << std::setfill(L'0') << localTime.tm_min << L':' << std::setw(2) << localTime.tm_sec;
	_time = timeStream.str();
}

//----------------------------------------------------------------------------------------------------------------------
// Timestamp string functions
//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetDate() const
{
	return _date;
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetFilenameDate() const
{
	return _date;
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetTime() const
{
	return _time;
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetFilenameTime() const
{
	std::wstring filenameTime = _time;
	std::wstring::size_type pos = filenameTime.find_first_of(L':');
	while (pos != std::wstring::npos)
	{
		filenameTime[pos] = L'.';
		pos = filenameTime.find_first_of(L':');
	}
	return filenameTime;
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetTimestamp() const
{
	return GetDate() + L' ' + GetTime();
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring Timestamp::GetFilenameTimestamp() const
{
	return GetFilenameDate() + L' ' + GetFilenameTime();
}
