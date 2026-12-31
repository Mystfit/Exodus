#include "HierarchicalStorageTree.h"
#include <sstream>

#ifdef EXODUS_NO_WIN32
//----------------------------------------------------------------------------------------------------------------------
// The standard functions which classify characters depend on the locale of the process. With the default locale, only ASCII
// characters are considered to be printable. The locale belongs to the host, so we can't rely on it here.
static bool IsPrintableCharacter(wchar_t character)
{
	unsigned int code = (unsigned int)character;
	bool isControl = (code < 0x20) || ((code >= 0x7F) && (code <= 0x9F));
	bool isWhitespaceOtherThanSpace = (code == 0x1680) || ((code >= 0x2000) && (code <= 0x200A)) || (code == 0x2028) || (code == 0x2029) || (code == 0x205F) || (code == 0x3000);
	return !isControl && !isWhitespaceOtherThanSpace;
}
#endif

//----------------------------------------------------------------------------------------------------------------------
// Constructors
//----------------------------------------------------------------------------------------------------------------------
HierarchicalStorageTree::HierarchicalStorageTree()
:_allowSeparateBinaryData(true), _storageMode(StorageMode::XML)
{
	_root = new HierarchicalStorageNode();
}

//----------------------------------------------------------------------------------------------------------------------
HierarchicalStorageTree::~HierarchicalStorageTree()
{
	delete _root;
}

//----------------------------------------------------------------------------------------------------------------------
void HierarchicalStorageTree::Initialize()
{
	_root->Initialize();
}

//----------------------------------------------------------------------------------------------------------------------
// Save/Load functions
//----------------------------------------------------------------------------------------------------------------------
bool HierarchicalStorageTree::SaveTree(Stream::IStream& target)
{
	return SaveNode(*_root, target, L"");
}

//----------------------------------------------------------------------------------------------------------------------
bool HierarchicalStorageTree::LoadTree(Stream::IStream& source)
{
	// Load the contents of the source stream into a buffer of unicode characters
	std::wstring buffer;
	Stream::ViewText view(source);
	if (!view.ReadTextString(buffer, false))
	{
		return false;
	}
	if (buffer.empty())
	{
		return false;
	}

	// Create a new expat XML parser
#ifdef _WIN32
	const char* parserData = (const char*)&buffer[0];
	int parserDataSize = (int)(buffer.size() * sizeof(wchar_t));
	XML_Parser parser = XML_ParserCreate(NULL);
#else
	std::string encodedBuffer = UTF16ToUTF8(buffer);
	const char* parserData = encodedBuffer.c_str();
	int parserDataSize = (int)encodedBuffer.size();
	XML_Parser parser = XML_ParserCreate("UTF-8");
#endif
	if (parser == 0)
	{
		return false;
	}

	// Set our callback handlers for the parser
	XML_SetUserData(parser, this);
	XML_SetElementHandler(parser, LoadStartElement, LoadEndElement);
	XML_SetCharacterDataHandler(parser, LoadData);

	// Parse the XML data
	_currentNodeDuringLoad = 0;
	if (XML_Parse(parser, parserData, parserDataSize, 1) != XML_STATUS_OK)
	{
		// If XML parsing failed, set the error string, and return false.
		std::wstringstream errorStream;
		errorStream << XML_ErrorString(XML_GetErrorCode(parser)) << L" at line " << XML_GetCurrentLineNumber(parser);
		_errorString = errorStream.str();
		XML_ParserFree(parser);
		return false;
	}

	// Free the XML parser
	XML_ParserFree(parser);

	return true;
}

//----------------------------------------------------------------------------------------------------------------------
bool HierarchicalStorageTree::SaveNode(IHierarchicalStorageNode& node, Stream::IStream& stream, const std::wstring& indentPrefix) const
{
	Stream::ViewText streamView(stream);

	// Open key
	streamView << indentPrefix << L'<' << node.GetName();

	// Write attributes
	std::list<IHierarchicalStorageAttribute*> attributeList = node.GetAttributeList();
	for (std::list<IHierarchicalStorageAttribute*>::const_iterator i = attributeList.begin(); i != attributeList.end(); ++i)
	{
		std::wstring name = (*i)->GetName();
		std::wstring value = (*i)->GetValue();
		std::wstring finalValue;
		for (unsigned int valuePos = 0; valuePos < value.length(); ++valuePos)
		{
			if (IsCharacterReserved(value[valuePos]))
			{
				finalValue += GetNumericCharacterReference(value[valuePos]);
			}
			else
			{
				finalValue.push_back(value[valuePos]);
			}
		}
		streamView << L' ' << name << L"=\"" << finalValue << L"\"";
	}
	if (node.GetBinaryDataPresent())
	{
		streamView << L" BinaryDataPresent=\"1\"";
		if (GetSeparateBinaryDataEnabled() && !node.GetInlineBinaryDataEnabled())
		{
			streamView << L" SeparateBinaryData=\"1\"";
		}
	}

	std::list<IHierarchicalStorageNode*> childList = node.GetChildList();
	if (childList.empty() && !node.GetBinaryDataPresent() && node.GetData().empty())
	{
		// If this entity contains no children and no data, shortcut the rest of the save
		// process and use an empty element tag.
		streamView << L" />";
	}
	else
	{
		// If we need to output a full open/close key pair, close the opening value, and
		// continue with the save process.
		streamView << L'>';

		// Write data
		if (!node.GetBinaryDataPresent())
		{
			std::wstring data = node.GetData();
			std::wstring finalData;
			for (unsigned int i = 0; i < data.length(); ++i)
			{
				if (IsCharacterReserved(data[i]))
				{
					finalData += GetNumericCharacterReference(data[i]);
				}
				else
				{
					finalData.push_back(data[i]);
				}
			}
			streamView << finalData;
		}
		else
		{
			// Check whether the binary data should be saved in a separate file, or saved
			// within the XML tree in inline form.
			if (GetSeparateBinaryDataEnabled() && !node.GetInlineBinaryDataEnabled())
			{
				// Output the name of the separate binary storage buffer
				streamView << node.GetBinaryDataBufferName();
			}
			else
			{
				// Save binary data in the XML structure
				Stream::IStream::SizeType readCount = (node.GetBinaryDataBufferStream().Size() / (Stream::IStream::SizeType)sizeof(unsigned char));
				std::vector<unsigned char> buffer((size_t)readCount);
				node.ExtractBinaryData(buffer);
				for (unsigned int i = 0; i < buffer.size(); ++i)
				{
					streamView << Stream::Hex(2) << buffer[i];
				}
			}
		}

		// Write child elements
		if (!childList.empty())
		{
			streamView << L"\n";
			for (std::list<IHierarchicalStorageNode*>::const_iterator i = childList.begin(); i != childList.end(); ++i)
			{
				//##TODO## Add error handling
				SaveNode(*(*i), stream, indentPrefix + L'\t');
			}
			streamView << indentPrefix;
		}

		// Close key
		streamView << L"</" << node.GetName() << L'>';
	}

	// Move to a new line in preparation for the next entity
	streamView << L"\n";
	return true;
}

//----------------------------------------------------------------------------------------------------------------------
void XMLCALL HierarchicalStorageTree::LoadStartElement(void *userData, const XML_Char *aname, const XML_Char **aatts)
{
	HierarchicalStorageTree* tree = (HierarchicalStorageTree*)userData;
	HierarchicalStorageNode* node = 0;
	if (tree->_currentNodeDuringLoad == 0)
	{
		node = tree->_root;
		tree->_currentNodeDuringLoad = node;
	}
	else
	{
		node = (HierarchicalStorageNode*)(&tree->_currentNodeDuringLoad->CreateChild());
		tree->_currentNodeDuringLoad = node;
	}

	node->SetName(ConvertParserText(aname));
	while (*aatts != 0)
	{
		std::wstring name;
		std::wstring value;
		name = ConvertParserText(*(aatts++));
		if (*aatts != 0)
		{
			value = ConvertParserText(*(aatts++));
			node->CreateAttribute(name, value);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
void XMLCALL HierarchicalStorageTree::LoadEndElement(void *userData, const XML_Char *aname)
{
	HierarchicalStorageTree* tree = (HierarchicalStorageTree*)userData;
	if (tree->_currentNodeDuringLoad != 0)
	{
		tree->_currentNodeDuringLoad = &tree->_currentNodeDuringLoad->GetParent();
	}
}

//----------------------------------------------------------------------------------------------------------------------
void XMLCALL HierarchicalStorageTree::LoadData(void *userData, const XML_Char *s, int len)
{
	HierarchicalStorageTree* tree = (HierarchicalStorageTree*)userData;

	// Append all printable characters to the data stream
	std::wstring data;
	if (!tree->_currentNodeDuringLoad->GetBinaryDataPresent())
	{
		data = tree->_currentNodeDuringLoad->GetData();
	}
	std::wstring text = ConvertParserText(std::basic_string<XML_Char>(s, (size_t)len));
	for (size_t i = 0; i < text.size(); ++i)
	{
		// Exclude all characters that are not printable, and exclude all whitespace
		// characters with the exception of space. Both halves of a surrogate pair are retained, as they can't be
		// classified separately.
		bool isSurrogate = ((text[i] & 0xF800) == 0xD800);
#ifndef EXODUS_NO_WIN32
		bool isIncluded = (iswprint(text[i]) != 0) && ((iswspace(text[i]) == 0) || (text[i] == L' '));
#else
		bool isIncluded = IsPrintableCharacter(text[i]);
#endif
		if (isSurrogate || isIncluded)
		{
			data.push_back(text[i]);
		}
	}
	if (tree->_currentNodeDuringLoad->IsAttributePresent(L"BinaryDataPresent"))
	{
		tree->_currentNodeDuringLoad->SetBinaryDataPresent(true);
		if (tree->_currentNodeDuringLoad->IsAttributePresent(L"SeparateBinaryData"))
		{
			tree->_currentNodeDuringLoad->SetInlineBinaryDataEnabled(false);
			// Load the name of the separate binary storage buffer
			tree->_currentNodeDuringLoad->SetBinaryDataBufferName(tree->_currentNodeDuringLoad->GetBinaryDataBufferName() + data);
		}
		else
		{
			tree->_currentNodeDuringLoad->SetInlineBinaryDataEnabled(true);
			// Load inline binary data from the XML structure
			size_t charPos = 0;
			while ((data.length() - charPos) >= 2)
			{
				std::wstringstream dataStream;
				dataStream << data[charPos + 0] << data[charPos + 1];
				unsigned int byte;
				dataStream >> std::hex >> byte;

				Stream::IStream& bufferStream = tree->_currentNodeDuringLoad->GetBinaryDataBufferStream();
				bufferStream.WriteData((unsigned char)byte);

				charPos += 2;
			}
		}
	}
	else
	{
		tree->_currentNodeDuringLoad->SetData(data);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Storage mode functions
//----------------------------------------------------------------------------------------------------------------------
HierarchicalStorageTree::StorageMode HierarchicalStorageTree::GetStorageMode() const
{
	return _storageMode;
}

//----------------------------------------------------------------------------------------------------------------------
void HierarchicalStorageTree::SetStorageMode(StorageMode astorageMode)
{
	_storageMode = astorageMode;
}

//----------------------------------------------------------------------------------------------------------------------
bool HierarchicalStorageTree::GetSeparateBinaryDataEnabled() const
{
	return _allowSeparateBinaryData;
}

//----------------------------------------------------------------------------------------------------------------------
void HierarchicalStorageTree::SetSeparateBinaryDataEnabled(bool state)
{
	_allowSeparateBinaryData = state;
}

//----------------------------------------------------------------------------------------------------------------------
// Node access functions
//----------------------------------------------------------------------------------------------------------------------
IHierarchicalStorageNode& HierarchicalStorageTree::GetRootNode() const
{
	return *_root;
}

//----------------------------------------------------------------------------------------------------------------------
// Error handling functions
//----------------------------------------------------------------------------------------------------------------------
Marshal::Ret<std::wstring> HierarchicalStorageTree::GetErrorString() const
{
	return _errorString;
}

//----------------------------------------------------------------------------------------------------------------------
// Node access functions
//----------------------------------------------------------------------------------------------------------------------
Marshal::Ret<std::list<IHierarchicalStorageNode*>> HierarchicalStorageTree::GetBinaryDataNodeList()
{
	std::list<IHierarchicalStorageNode*> binaryEntityList;
	_root->AddBinaryDataEntitiesToList(binaryEntityList);
	return binaryEntityList;
}

//----------------------------------------------------------------------------------------------------------------------
// Reserved character substitution functions
//----------------------------------------------------------------------------------------------------------------------
bool HierarchicalStorageTree::IsCharacterReserved(wchar_t character) const
{
	switch (character)
	{
	case L'\t':
	case L'\n':
	case L'\"':
	case L'\'':
	case L'>':
	case L'<':
	case L'&':
	case L'%':
		return true;
	}
	return false;
}

//----------------------------------------------------------------------------------------------------------------------
std::wstring HierarchicalStorageTree::GetNumericCharacterReference(wchar_t character) const
{
	std::wstringstream substitution;
	substitution << L"&#" << (unsigned int)character << L';';
	return substitution.str();
}
