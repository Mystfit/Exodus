// Controls each part of the console separately
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include <algorithm>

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
void AddSystemWindows(Debugger& debugger)
{
	debugger.AddWindow(new DeviceControlWindow(debugger));
}
