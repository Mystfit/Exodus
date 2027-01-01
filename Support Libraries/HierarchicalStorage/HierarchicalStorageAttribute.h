#ifndef __HIERARCHICALSTORAGEATTRIBUTE_H__
#define __HIERARCHICALSTORAGEATTRIBUTE_H__
#include "HierarchicalStorageInterface/HierarchicalStorageInterface.pkg"
#include "Stream/Stream.pkg"

class HierarchicalStorageAttribute :public IHierarchicalStorageAttribute
{
	// This needs direct access to the data to load and save it quickly in binary form
	friend class HierarchicalStorageTree;

public:
	// Constructors
	HierarchicalStorageAttribute();
	explicit HierarchicalStorageAttribute(const std::wstring& name);

	// Name functions
	virtual Marshal::Ret<std::wstring> GetName() const;
	virtual void SetName(const Marshal::In<std::wstring>& name);

protected:
	// Stream functions
	virtual void ResetInternalStreamPosition() const;
	virtual void EmptyInternalStream();
	virtual Stream::IStream& GetInternalStream() const;

private:
	// Constants
	// A tree can have thousands of entries, and almost all of them are very small. The default
	// for a buffer is much larger than this, and makes it slow to save and load a tree.
	static const Stream::IStream::SizeType BufferSizeIncrement = 32;

private:
	std::wstring _name;
	mutable Stream::Buffer _buffer;
};

#endif
