#ifndef __HIERARCHICALSTORAGETREE_H__
#define __HIERARCHICALSTORAGETREE_H__
#define XML_STATIC
// Expat only supports using wchar_t for text where it's a UTF-16 code unit, as it is on Windows. On all other platforms,
// text is passed to and from expat using UTF-8 encoding.
#ifdef _WIN32
#define XML_UNICODE_WCHAR_T
#endif
#include <expat.h>
#include "HierarchicalStorageInterface/HierarchicalStorageInterface.pkg"
#include "HierarchicalStorageNode.h"
#include "DataConversion/DataConversion.pkg"
#include <vector>

class HierarchicalStorageTree :public IHierarchicalStorageTree
{
public:
	// Constructors
	HierarchicalStorageTree();
	~HierarchicalStorageTree();
	void Initialize();

	// Save/Load functions. The storage mode selects the format. The binary format is much faster than XML, and always contains all
	// of the binary data. It keeps the names of everything, so it's no more dependent on the version of a device than XML is.
	virtual bool SaveTree(Stream::IStream& target);
	virtual bool LoadTree(Stream::IStream& source);

	// Storage mode functions
	virtual StorageMode GetStorageMode() const;
	virtual void SetStorageMode(StorageMode astorageMode);
	virtual bool GetSeparateBinaryDataEnabled() const;
	virtual void SetSeparateBinaryDataEnabled(bool state);

	// Error handling functions
	virtual Marshal::Ret<std::wstring> GetErrorString() const;

	// Node access functions
	virtual IHierarchicalStorageNode& GetRootNode() const;
	virtual Marshal::Ret<std::list<IHierarchicalStorageNode*>> GetBinaryDataNodeList();

private:
	// Structures
	struct BinaryWriter;
	struct BinaryReader;

private:
	// Save/Load functions
	bool SaveTreeXML(Stream::IStream& target);
	bool LoadTreeXML(Stream::IStream& source);
	bool SaveTreeBinary(Stream::IStream& target) const;
	bool LoadTreeBinary(Stream::IStream& source);
	bool SaveNode(IHierarchicalStorageNode& node, Stream::IStream& stream, const std::wstring& indentPrefix) const;
	static void XMLCALL LoadStartElement(void *userData, const XML_Char *aname, const XML_Char **aatts);
	static void XMLCALL LoadEndElement(void *userData, const XML_Char *aname);
	static void XMLCALL LoadData(void *userData, const XML_Char *s, int len);
#ifdef _WIN32
	static inline std::wstring ConvertParserText(const std::wstring& text) { return text; }
#else
	static inline std::wstring ConvertParserText(const std::string& text) { return UTF8ToUTF16(text); }
#endif

	// Reserved character substitution functions
	bool IsCharacterReserved(wchar_t character) const;
	std::wstring GetNumericCharacterReference(wchar_t character) const;
	std::wstring EscapeReservedCharacters(const std::wstring& text) const;

private:
	StorageMode _storageMode;
	HierarchicalStorageNode* _root;
	IHierarchicalStorageNode* _currentNodeDuringLoad;
	mutable std::wstring _errorString;
	bool _allowSeparateBinaryData;
};

#endif
