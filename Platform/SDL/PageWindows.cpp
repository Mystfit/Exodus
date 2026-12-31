// Windows for the pages of values that devices describe themselves, like the registers of the processors
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include <algorithm>

typedef IGenericAccessGroupEntry::GroupEntryType EntryType;

//----------------------------------------------------------------------------------------------------------------------
class PageWindow :public DebuggerWindow
{
public:
	PageWindow(Debugger& debugger, const std::string& deviceName, const std::string& title)
	:DebuggerWindow(debugger, deviceName, title, 60, 24), _deviceName(deviceName), _pageTitle(title)
	{ }

protected:
	virtual void Draw()
	{
		IGenericAccess* device = dynamic_cast<IGenericAccess*>(_debugger.GetDevice(_deviceName));
		for (unsigned int i = 0; (device != nullptr) && (i < device->GetGenericAccessPageCount()); ++i)
		{
			const IGenericAccessPage* page = device->GetGenericAccessPage(i);
			if (UTF16ToUTF8(page->GetTitle()) == _pageTitle)
			{
				DrawGroup(*device, *page->GetContentRoot());
				return;
			}
		}
		ImGui::TextDisabled("Not available");
	}

private:
	static std::string GetLabel(const IGenericAccessGroupEntry& entry)
	{
		if (entry.GetGroupEntryType() == EntryType::Data)
		{
			return UTF16ToUTF8(((const IGenericAccessGroupDataEntry&)entry).GetName());
		}
		return UTF16ToUTF8(((const IGenericAccessGroupSingleSelectionList&)entry).GetName());
	}

	static bool IsPath(IGenericAccess& device, const IGenericAccessGroupEntry& entry)
	{
		const IGenericAccessDataInfo* info = (entry.GetGroupEntryType() == EntryType::Data)? device.GetGenericDataInfo(((const IGenericAccessGroupDataEntry&)entry).GetDataID()): nullptr;
		return (info != nullptr) && ((info->GetType() == IGenericAccessDataValue::DataType::FilePath) || (info->GetType() == IGenericAccessDataValue::DataType::FolderPath) || (info->GetType() == IGenericAccessDataValue::DataType::String));
	}

	void DrawGroup(IGenericAccess& device, const IGenericAccessGroup& group)
	{
		// Values which are next to each other share the width of the window
		std::list<IGenericAccessGroupEntry*> entries = group.GetEntries();
		std::vector<const IGenericAccessGroupEntry*> values;
		int id = 0;
		for (const IGenericAccessGroupEntry* entry : entries)
		{
			if (!entry->IsGroup() && ((entry->GetGroupEntryType() == EntryType::Data) || (entry->GetGroupEntryType() == EntryType::SingleSelectionList)))
			{
				values.push_back(entry);
				continue;
			}
			ImGui::PushID(id++);
			DrawValues(device, values);
			values.clear();
			if (entry->IsGroup())
			{
				const IGenericAccessGroup& childGroup = *(const IGenericAccessGroup*)entry;
				if (ImGui::TreeNodeEx(UTF16ToUTF8(childGroup.GetName()).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
				{
					DrawGroup(device, childGroup);
					ImGui::TreePop();
				}
			}
			else if (entry->GetGroupEntryType() == EntryType::Command)
			{
				const IGenericAccessGroupCommandEntry& command = *(const IGenericAccessGroupCommandEntry*)entry;
				const IGenericAccessCommandInfo* info = device.GetGenericCommandInfo(command.GetCommandID());
				ImGui::BeginDisabled((info == nullptr) || !info->GetCanExecute());
				if (ImGui::Button(UTF16ToUTF8(command.GetName()).c_str()))
				{
					device.ExecuteGenericCommand(command.GetCommandID(), command.GetDataContext());
				}
				ImGui::EndDisabled();
			}
			ImGui::PopID();
		}
		ImGui::PushID(id);
		DrawValues(device, values);
		ImGui::PopID();
	}

	void DrawValues(IGenericAccess& device, const std::vector<const IGenericAccessGroupEntry*>& values)
	{
		if (values.empty())
		{
			return;
		}
		float labelWidth = 0;
		bool wide = false;
		for (const IGenericAccessGroupEntry* entry : values)
		{
			labelWidth = std::max(labelWidth, ImGui::CalcTextSize(GetLabel(*entry).c_str()).x);
			wide |= IsPath(device, *entry) || (entry->GetGroupEntryType() == EntryType::SingleSelectionList);
		}
		float spacing = ImGui::GetStyle().ItemSpacing.x * 3;
		int columnCount = wide? 1: std::clamp((int)(ImGui::GetContentRegionAvail().x / (labelWidth + GetEditWidth(9) + spacing)), 1, 8);
		columnCount = std::min(columnCount, (int)values.size());
		if (!ImGui::BeginTable("Values", columnCount * 2, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoHostExtendX))
		{
			return;
		}

		// Put them in order down each column
		int rowCount = ((int)values.size() + columnCount - 1) / columnCount;
		for (int row = 0; row < rowCount; ++row)
		{
			for (int column = 0; column < columnCount; ++column)
			{
				size_t index = (size_t)((column * rowCount) + row);
				ImGui::TableNextColumn();
				if (index >= values.size())
				{
					ImGui::TableNextColumn();
					continue;
				}
				ImGui::PushID((int)index);
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(GetLabel(*values[index]).c_str());
				ImGui::TableNextColumn();
				DrawValue(device, *values[index]);
				ImGui::PopID();
			}
		}
		ImGui::EndTable();
	}

	void DrawValue(IGenericAccess& device, const IGenericAccessGroupEntry& entry)
	{
		if (entry.GetGroupEntryType() == EntryType::SingleSelectionList)
		{
			DrawSelectionList(device, (const IGenericAccessGroupSingleSelectionList&)entry);
			return;
		}
		unsigned int dataID = ((const IGenericAccessGroupDataEntry&)entry).GetDataID();
		if (!IsPath(device, entry))
		{
			DrawGenericData(device, dataID, entry.GetDataContext());
			return;
		}

		// The window for choosing a file can still be open after the device has gone, so find it again then
		DrawGenericData(device, dataID, entry.GetDataContext(), std::max(ImGui::GetContentRegionAvail().x - GetEditWidth(4), GetEditWidth(40)));
		const IGenericAccessDataInfo& info = *device.GetGenericDataInfo(dataID);
		if (info.GetType() == IGenericAccessDataValue::DataType::FilePath)
		{
			ImGui::SameLine();
			if (ImGui::Button("..."))
			{
				std::wstring currentPath;
				device.ReadGenericData(dataID, entry.GetDataContext(), currentPath);
				Debugger& debugger = _debugger;
				std::string deviceName = _deviceName;
				const IGenericAccess::DataContext* context = entry.GetDataContext();
				_debugger.ChooseFile(info.GetFilePathCreatingTarget(), {{"All files", "*"}}, UTF16ToUTF8(currentPath), [&debugger, deviceName, dataID, context](const std::string& path)
				{
					IGenericAccess* target = dynamic_cast<IGenericAccess*>(debugger.GetDevice(deviceName));
					if (target != nullptr)
					{
						target->WriteGenericData(dataID, context, UTF8ToUTF16(path));
					}
				});
			}
		}
	}

	static void DrawSelectionList(IGenericAccess& device, const IGenericAccessGroupSingleSelectionList& list)
	{
		std::wstring value;
		device.ReadGenericData(list.GetDataID(), list.GetDataContext(), value);
		std::list<std::pair<const IGenericAccessDataValue*, const IGenericAccessDataValue*>> options = list.GetSelectionList();
		std::string selectedName = UTF16ToUTF8(value);
		for (const auto& option : options)
		{
			if (option.second->GetValueString().Get() == value)
			{
				selectedName = UTF16ToUTF8(option.first->GetValueString());
			}
		}
		ImGui::SetNextItemWidth(GetEditWidth(26));
		if (ImGui::BeginCombo("##List", selectedName.c_str()))
		{
			for (const auto& option : options)
			{
				std::string name = UTF16ToUTF8(option.first->GetValueString());
				if (ImGui::Selectable(name.c_str(), name == selectedName))
				{
					device.WriteGenericData(list.GetDataID(), list.GetDataContext(), option.second->GetValueString().Get());
				}
			}
			ImGui::EndCombo();
		}
	}

private:
	std::string _deviceName;
	std::string _pageTitle;
};

//----------------------------------------------------------------------------------------------------------------------
void AddPageWindows(Debugger& debugger, IGenericAccess& device, const std::string& name)
{
	bool isProcessor = (dynamic_cast<IProcessor*>(&device) != nullptr);
	for (unsigned int i = 0; i < device.GetGenericAccessPageCount(); ++i)
	{
		// Settings are for the Windows version, and breakpoints have their own window
		const IGenericAccessPage* page = device.GetGenericAccessPage(i);
		std::string title = UTF16ToUTF8(page->GetTitle());
		if ((page->GetPageType() != IGenericAccessPage::Type::Settings) && !(isProcessor && (title == "Breakpoints")))
		{
			debugger.AddWindow(new PageWindow(debugger, name, title));
		}
	}
}
