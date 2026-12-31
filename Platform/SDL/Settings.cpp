#include "Settings.h"
#include "DataConversion/DataConversion.pkg"
#include "HierarchicalStorage/HierarchicalStorage.pkg"
#include "Stream/Stream.pkg"
#include <stdlib.h>

//----------------------------------------------------------------------------------------------------------------------
Settings::Settings(const std::string& path)
:_path(path)
{ }

//----------------------------------------------------------------------------------------------------------------------
void Settings::Load()
{
	Stream::File file(Stream::IStream::TextEncoding::UTF8);
	HierarchicalStorageTree tree;
	if (!file.Open(UTF8ToUTF16(_path), Stream::File::OpenMode::ReadOnly, Stream::File::CreateMode::Open))
	{
		return;
	}
	file.ProcessByteOrderMark();
	if (!tree.LoadTree(file))
	{
		return;
	}
	std::list<IHierarchicalStorageNode*> children = tree.GetRootNode().GetChildList();
	for (IHierarchicalStorageNode* child : children)
	{
		std::wstring name;
		std::wstring value;
		if (child->ExtractAttribute(L"Name", name) && child->ExtractAttribute(L"Value", value))
		{
			_values[UTF16ToUTF8(name)] = UTF16ToUTF8(value);
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool Settings::Save() const
{
	HierarchicalStorageTree tree;
	tree.GetRootNode().SetName(L"Settings");
	for (const std::pair<const std::string, std::string>& value : _values)
	{
		tree.GetRootNode().CreateChild(L"Setting").CreateAttribute(L"Name", UTF8ToUTF16(value.first)).CreateAttribute(L"Value", UTF8ToUTF16(value.second));
	}
	Stream::File file(Stream::IStream::TextEncoding::UTF8);
	if (!file.Open(UTF8ToUTF16(_path), Stream::File::OpenMode::WriteOnly, Stream::File::CreateMode::Create))
	{
		return false;
	}
	file.InsertByteOrderMark();
	return tree.SaveTree(file);
}

//----------------------------------------------------------------------------------------------------------------------
std::string Settings::Get(const std::string& name, const std::string& defaultValue) const
{
	std::map<std::string, std::string>::const_iterator value = _values.find(name);
	return (value != _values.end())? value->second: defaultValue;
}

//----------------------------------------------------------------------------------------------------------------------
int Settings::GetInt(const std::string& name, int defaultValue) const
{
	std::string value = Get(name);
	return value.empty()? defaultValue: atoi(value.c_str());
}

//----------------------------------------------------------------------------------------------------------------------
void Settings::Set(const std::string& name, const std::string& value)
{
	_values[name] = value;
}

//----------------------------------------------------------------------------------------------------------------------
void Settings::SetInt(const std::string& name, int value)
{
	Set(name, std::to_string(value));
}
