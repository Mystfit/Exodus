// The event log, and a window which controls each part of the console separately
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include <algorithm>
#include <fstream>

//----------------------------------------------------------------------------------------------------------------------
class DeviceControlWindow :public DebuggerWindow
{
public:
	DeviceControlWindow(Debugger& debugger)
	:DebuggerWindow(debugger, "System", "Device Control", 76, 20)
	{ }

protected:
	virtual void Draw()
	{
		EmulatorHost& host = _debugger.GetHost();
		ISystemGUIInterface& system = host.GetSystem();
		ImGui::BeginDisabled(!host.IsROMLoaded());
		if (ImGui::Button("Run for"))
		{
			host.Stop();
			system.ExecuteSystemStep((double)_time);
		}
		ImGui::EndDisabled();
		ImGui::SameLine();

		// This waits until it finishes, so limit it to one second
		if (EditDecimal("nanoseconds", _time, 10, _time))
		{
			_time = std::clamp(_time, 1u, 1000000000u);
		}
		ImGui::SameLine();
		EditDecimal("steps for each device", _stepCount, 5, _stepCount);
		_stepCount = std::clamp(_stepCount, 1u, 10000u);

		if (!ImGui::BeginTable("Devices", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY))
		{
			return;
		}
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Device", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##Step", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("##Initialize", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Clock (Hz)", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableHeadersRow();
		for (IDevice* device : _debugger.GetDevices())
		{
			if (device->GetUpdateMethod() != IDevice::UpdateMethod::Step)
			{
				continue;
			}
			ImGui::PushID(device);
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(UTF16ToUTF8(device->GetDeviceInstanceName()).c_str());
			ImGui::TableNextColumn();
			bool enabled = device->GetDeviceContext()->DeviceEnabled();
			if (ImGui::Checkbox("##Enabled", &enabled))
			{
				bool running = host.IsRunning();
				host.Stop();
				device->GetDeviceContext()->SetDeviceEnabled(enabled);
				if (running)
				{
					host.Run();
				}
			}
			ImGui::TableNextColumn();
			ImGui::BeginDisabled(!host.IsROMLoaded());
			if (ImGui::Button("Step"))
			{
				host.Stop();
				for (unsigned int i = 0; i < _stepCount; ++i)
				{
					system.ExecuteDeviceStep(device);
				}
			}
			ImGui::EndDisabled();
			ImGui::TableNextColumn();
			if (ImGui::Button("Reset"))
			{
				bool running = host.IsRunning();
				host.Stop();
				system.InitializeDevice(device);
				if (running)
				{
					host.Run();
				}
			}
			ImGui::TableNextColumn();
			IProcessor* processor = dynamic_cast<IProcessor*>(device);
			if (processor != nullptr)
			{
				unsigned int clockSpeed;
				if (EditDecimal("##Clock", (unsigned int)(processor->GetClockSpeed() + 0.5), 9, clockSpeed) && (clockSpeed > 0))
				{
					processor->OverrideClockSpeed((double)clockSpeed);
				}
				ImGui::SameLine();
				if (ImGui::Button("Restore"))
				{
					processor->RestoreClockSpeed();
				}
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

private:
	unsigned int _time = 1000000;
	unsigned int _stepCount = 1;
};

//----------------------------------------------------------------------------------------------------------------------
class EventLogWindow :public DebuggerWindow
{
public:
	EventLogWindow(Debugger& debugger)
	:DebuggerWindow(debugger, "System", "Event Log", 90, 20)
	{ }

protected:
	virtual void Draw()
	{
		// Copy the log when it changes. The newest entry is first.
		ISystemGUIInterface& system = _debugger.GetHost().GetSystem();
		unsigned int token = system.GetEventLogLastModifiedToken();
		if (!_loaded || (token != _token))
		{
			_entries = system.GetEventLog();
			_token = token;
			_loaded = true;
		}

		// Settings
		for (Level& level : _levels)
		{
			ImGui::Checkbox(level.name, &level.shown);
			ImGui::SameLine();
		}
		if (ImGui::Button("Clear"))
		{
			system.ClearEventLog();
		}
		ImGui::SameLine();
		if (ImGui::Button("Save..."))
		{
			_debugger.ChooseFile(true, {{"CSV files", "csv"}}, "", [this](const std::string& path) { Save(Debugger::AddExtension(path, ".csv")); });
		}
		if (!_message.empty())
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", _message.c_str());
		}

		if (!ImGui::BeginTable("Entries", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
		{
			return;
		}
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(13));
		ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(16));
		ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(18));
		ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableHeadersRow();
		for (std::vector<ISystemGUIInterface::SystemLogEntry>::const_reverse_iterator entry = _entries.rbegin(); entry != _entries.rend(); ++entry)
		{
			if (!IsShown(*entry))
			{
				continue;
			}
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(UTF16ToUTF8(entry->eventTimeString).c_str());
			ImGui::TableNextColumn();
			bool problem = (entry->eventLevel == ILogEntry::EventLevel::Error) || (entry->eventLevel == ILogEntry::EventLevel::Critical);
			ImGui::PushStyleColor(ImGuiCol_Text, problem? ChangedColor: ((entry->eventLevel == ILogEntry::EventLevel::Warning)? LockedColor: ImGui::GetColorU32(ImGuiCol_Text)));
			ImGui::TextUnformatted(UTF16ToUTF8(entry->eventLevelString).c_str());
			ImGui::PopStyleColor();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(UTF16ToUTF8(entry->source).c_str());
			ImGui::TableNextColumn();
			ImGui::TextWrapped("%s", UTF16ToUTF8(entry->text).c_str());
		}
		if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
		{
			ImGui::SetScrollHereY(1.0f);
		}
		ImGui::EndTable();
	}

private:
	struct Level { ILogEntry::EventLevel level; const char* name; bool shown; };

private:
	bool IsShown(const ISystemGUIInterface::SystemLogEntry& entry) const
	{
		return std::any_of(std::begin(_levels), std::end(_levels), [&](const Level& level) { return level.shown && (level.level == entry.eventLevel); });
	}

	void Save(const std::string& path)
	{
		std::ofstream file(path, std::ios::binary);
		for (std::vector<ISystemGUIInterface::SystemLogEntry>::const_reverse_iterator entry = _entries.rbegin(); entry != _entries.rend(); ++entry)
		{
			if (IsShown(*entry))
			{
				file << Quote(entry->eventTimeString) << ',' << Quote(entry->eventLevelString) << ',' << Quote(entry->source) << ',' << Quote(entry->text) << "\n";
			}
		}
		file.close();
		_message = (file.good()? "Saved ": "Could not save ") + path;
	}

	static std::string Quote(const std::wstring& text)
	{
		std::string result = "\"";
		for (char character : UTF16ToUTF8(text))
		{
			result += (character == '"')? "\"\"": std::string(1, character);
		}
		return result + "\"";
	}

private:
	std::vector<ISystemGUIInterface::SystemLogEntry> _entries;
	unsigned int _token = 0;
	bool _loaded = false;
	std::string _message;
	Level _levels[5] = {{ILogEntry::EventLevel::Info, "Information", true}, {ILogEntry::EventLevel::Debug, "Debug", true}, {ILogEntry::EventLevel::Warning, "Warning", true},
		{ILogEntry::EventLevel::Error, "Error", true}, {ILogEntry::EventLevel::Critical, "Critical", true}};
};

//----------------------------------------------------------------------------------------------------------------------
void AddSystemWindows(Debugger& debugger)
{
	debugger.AddWindow(new EventLogWindow(debugger));
	debugger.AddWindow(new DeviceControlWindow(debugger));
}
