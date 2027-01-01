#ifndef __HIERARCHICALSTORAGENODE_H__
#define __HIERARCHICALSTORAGENODE_H__
#include "HierarchicalStorageInterface/HierarchicalStorageInterface.pkg"
#include "HierarchicalStorageAttribute.h"
#include "Stream/Stream.pkg"
#include <vector>
#include <map>
#include <string>

class HierarchicalStorageNode :public IHierarchicalStorageNode
{
	// This needs direct access to the data to load and save it quickly in binary form
	friend class HierarchicalStorageTree;

public:
	// Constructors
	HierarchicalStorageNode();
	explicit HierarchicalStorageNode(const std::wstring& name);
	~HierarchicalStorageNode();
	void Initialize();

	// Name functions
	virtual Marshal::Ret<std::wstring> GetName() const;
	virtual void SetName(const Marshal::In<std::wstring>& name);

	// Parent functions
	virtual IHierarchicalStorageNode& GetParent() const;

	// Content functions
	virtual bool IsEmpty() const;

	// Child functions
	virtual IHierarchicalStorageNode& CreateChild();
	virtual IHierarchicalStorageNode& CreateChild(const Marshal::In<std::wstring>& name);
	virtual void DeleteChild(IHierarchicalStorageNode& node);
	virtual Marshal::Ret<std::list<IHierarchicalStorageNode*>> GetChildList() const;
	virtual bool IsChildPresent(const Marshal::In<std::wstring>& name) const;
	virtual IHierarchicalStorageNode* GetChild(const Marshal::In<std::wstring>& name, const IHierarchicalStorageNode* searchAfterChildNode = 0) const;

	// Attribute functions
	using IHierarchicalStorageNode::CreateAttribute;
	virtual bool IsAttributePresent(const Marshal::In<std::wstring>& name) const;
	virtual IHierarchicalStorageAttribute* GetAttribute(const Marshal::In<std::wstring>& name) const;
	virtual IHierarchicalStorageAttribute& CreateAttribute(const Marshal::In<std::wstring>& name);
	virtual void DeleteAttribute(IHierarchicalStorageAttribute& attribute);
	virtual Marshal::Ret<std::list<IHierarchicalStorageAttribute*>> GetAttributeList() const;

	// Binary data functions
	virtual bool GetBinaryDataPresent() const;
	virtual void SetBinaryDataPresent(bool state);
	virtual Marshal::Ret<std::wstring> GetBinaryDataBufferName() const;
	virtual void SetBinaryDataBufferName(const Marshal::In<std::wstring>& name);
	virtual Stream::IStream& GetBinaryDataBufferStream();
	virtual bool GetInlineBinaryDataEnabled() const;
	virtual void SetInlineBinaryDataEnabled(bool state);
	void AddBinaryDataEntitiesToList(std::list<IHierarchicalStorageNode*>& binaryEntityList);

protected:
	// Stream functions
	virtual void ResetInternalStreamPosition() const;
	virtual Stream::IStream& GetInternalStream() const;

	// Common data functions
	virtual void ClearData();

private:
	// Parent functions
	void SetParent(HierarchicalStorageNode* parent);

private:
	// Typedefs
	typedef std::vector<HierarchicalStorageNode*> ChildList;
	typedef std::pair<std::wstring, HierarchicalStorageAttribute*> AttributeListEntry;
	// Note that this is a vector rather than a map, so that we can preserve the explicit
	// ordering of attributes.
	typedef std::vector<AttributeListEntry> AttributeList;

private:
	// Constants
	// A tree can have thousands of entries, and almost all of them are very small. The default
	// for a buffer is much larger than this, and makes it slow to save and load a tree.
	static const Stream::IStream::SizeType BufferSizeIncrement = 32;

private:
	std::wstring _name;
	HierarchicalStorageNode* _parent;
	ChildList _children;
	AttributeList _attributes;
	bool _binaryDataPresent;
	bool _inlineBinaryData;
	std::wstring _binaryDataName;
	mutable Stream::Buffer _dataStream;
};

#endif
