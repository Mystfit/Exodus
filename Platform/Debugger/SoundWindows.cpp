// Windows for debugging the YM2612. The pages for the PSG already show everything it has.
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "YM2612/IYM2612.h"

typedef IYM2612::IYM2612DataSource DataSource;
static const unsigned int ChannelCount = 6;
static const unsigned int OperatorCount = 4;
static const unsigned int RegisterCount = 0x200;

struct Value
{
	DataSource id;
	const char* name;
	const char* description;
};

//----------------------------------------------------------------------------------------------------------------------
class FMWindow :public DebuggerWindow
{
public:
	FMWindow(Debugger& debugger, const std::string& name, float width, float height)
	:DebuggerWindow(debugger, "YM2612", name, width, height)
	{ }

protected:
	virtual void Draw()
	{
		IYM2612* device = _debugger.FindDevice<IYM2612>();
		if (device == nullptr)
		{
			ImGui::TextDisabled("Not available");
			return;
		}
		Draw(*device);
	}
	virtual void Draw(IYM2612& device) = 0;

	static void DrawValue(IYM2612& device, const Value& value, const IGenericAccess::DataContext* context)
	{
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(value.name);
		if (value.description[0] != '\0')
		{
			ImGui::SetItemTooltip("%s", value.description);
		}
		ImGui::TableNextColumn();
		DrawGenericData(device, (unsigned int)value.id, context);
	}

	template<size_t Count> static void DrawValues(IYM2612& device, const char* id, const Value (&values)[Count], const IGenericAccess::DataContext* context, int columnCount)
	{
		if (ImGui::BeginTable(id, columnCount * 2, ImGuiTableFlags_SizingFixedFit))
		{
			for (const Value& value : values)
			{
				DrawValue(device, value, context);
			}
			ImGui::EndTable();
		}
	}
};

//----------------------------------------------------------------------------------------------------------------------
class FMDebuggerWindow :public FMWindow
{
public:
	FMDebuggerWindow(Debugger& debugger)
	:FMWindow(debugger, "Debugger", 72, 40)
	{ }

protected:
	virtual void Draw(IYM2612& device)
	{
		DrawKeys(device);
		if (ImGui::BeginTabBar("Channels"))
		{
			for (unsigned int channel = 0; channel < ChannelCount; ++channel)
			{
				if (ImGui::BeginTabItem(("Channel " + std::to_string(channel + 1)).c_str()))
				{
					ImGui::PushID((int)channel);
					DrawChannel(device, channel);
					ImGui::PopID();
					ImGui::EndTabItem();
				}
			}
			if (ImGui::BeginTabItem("Shared"))
			{
				DrawShared(device);
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
	}

private:
	static void DrawKeys(IYM2612& device)
	{
		if (!ImGui::BeginTable("Keys", ChannelCount + 1, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV))
		{
			return;
		}
		ImGui::TableNextColumn();
		ImGui::TextUnformatted("Keys");
		for (unsigned int channel = 0; channel < ChannelCount; ++channel)
		{
			ImGui::TableNextColumn();
			ImGui::Text("Channel %u", channel + 1);
		}
		for (unsigned int operatorNumber = 0; operatorNumber < OperatorCount; ++operatorNumber)
		{
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::Text("Operator %u", operatorNumber + 1);
			for (unsigned int channel = 0; channel < ChannelCount; ++channel)
			{
				IYM2612::OperatorDataContext context(channel, operatorNumber);
				ImGui::PushID((int)((channel * OperatorCount) + operatorNumber));
				ImGui::TableNextColumn();
				DrawGenericData(device, (unsigned int)DataSource::KeyState, &context);
				ImGui::PopID();
			}
		}
		ImGui::TableNextColumn();
		for (unsigned int channel = 0; channel < ChannelCount; ++channel)
		{
			ImGui::PushID((int)channel);
			ImGui::TableNextColumn();
			bool pressed = true;
			for (unsigned int i = 0; i < OperatorCount; ++i)
			{
				pressed &= device.GetKeyState(channel, i);
			}
			if (ImGui::Checkbox("All", &pressed))
			{
				for (unsigned int i = 0; i < OperatorCount; ++i)
				{
					device.SetKeyState(channel, i, pressed);
				}
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	static void DrawChannel(IYM2612& device, unsigned int channel)
	{
		static const Value channelValues[] = {
			{DataSource::FrequencyData, "Frequency", ""}, {DataSource::BlockData, "Block", "The octave"},
			{DataSource::AlgorithmData, "Algorithm", "How the operators are connected"}, {DataSource::FeedbackData, "Feedback", "How much of operator 1 is used to change itself"},
			{DataSource::OutputLeft, "Left", ""}, {DataSource::OutputRight, "Right", ""},
			{DataSource::AMSData, "AMS", "How much the LFO changes the volume"}, {DataSource::PMSData, "PMS", "How much the LFO changes the frequency"}};
		static const Value operatorValues[] = {
			{DataSource::TotalLevelData, "Total level", "0 is the loudest"}, {DataSource::MultipleData, "Multiple", ""}, {DataSource::DetuneData, "Detune", ""},
			{DataSource::AttackRateData, "Attack rate", ""}, {DataSource::DecayRateData, "Decay rate", ""}, {DataSource::SustainLevelData, "Sustain level", ""},
			{DataSource::SustainRateData, "Sustain rate", ""}, {DataSource::ReleaseRateData, "Release rate", ""}, {DataSource::KeyScaleData, "Key scale", "How much faster the envelope is for higher notes"},
			{DataSource::AmplitudeModulationEnabled, "Use AMS", ""}, {DataSource::SSGData, "SSG-EG", ""}, {DataSource::SSGEnabled, "SSG enabled", ""},
			{DataSource::SSGAttack, "SSG attack", ""}, {DataSource::SSGAlternate, "SSG alternate", ""}, {DataSource::SSGHold, "SSG hold", ""}};
		IYM2612::ChannelDataContext context(channel);
		DrawValues(device, "Channel", channelValues, &context, 4);
		ImGui::Separator();
		if (!ImGui::BeginTable("Operators", OperatorCount + 1, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV))
		{
			return;
		}
		ImGui::TableSetupColumn("");
		for (const char* title : {"Operator 1", "Operator 2", "Operator 3", "Operator 4"})
		{
			ImGui::TableSetupColumn(title);
		}
		ImGui::TableHeadersRow();
		auto drawRow = [&](const Value& value)
		{
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(value.name);
			if (value.description[0] != '\0')
			{
				ImGui::SetItemTooltip("%s", value.description);
			}
			for (unsigned int i = 0; i < OperatorCount; ++i)
			{
				IYM2612::OperatorDataContext operatorContext(channel, i);
				ImGui::PushID((int)i);
				ImGui::TableNextColumn();
				DrawGenericData(device, (unsigned int)value.id, &operatorContext);
				ImGui::PopID();
			}
		};
		for (const Value& value : operatorValues)
		{
			drawRow(value);
		}

		// The third channel can give each operator its own frequency
		if (channel == IYM2612::CHANNEL3)
		{
			drawRow({DataSource::FrequencyDataChannel3, "Frequency", "Used when the channel 3 mode isn't zero"});
			drawRow({DataSource::BlockDataChannel3, "Block", "Used when the channel 3 mode isn't zero"});
		}
		ImGui::EndTable();
	}

	static void DrawShared(IYM2612& device)
	{
		static const Value generalValues[] = {
			{DataSource::LFOEnabled, "LFO", ""}, {DataSource::LFOData, "LFO speed", ""},
			{DataSource::DACEnabled, "DAC", "Channel 6 plays samples"}, {DataSource::DACData, "DAC data", ""},
			{DataSource::CH3Mode, "Channel 3 mode", "Use a different frequency for each operator"}, {DataSource::TestData, "Test", ""},
			{DataSource::StatusRegister, "Status", ""}, {DataSource::BusyFlag, "Busy", ""}};
		static const Value timerValues[] = {
			{DataSource::TimerAData, "Timer A", ""}, {DataSource::TimerBData, "Timer B", ""}, {DataSource::TimerACurrentCounter, "Counter A", ""}, {DataSource::TimerBCurrentCounter, "Counter B", ""},
			{DataSource::TimerALoad, "Load A", ""}, {DataSource::TimerBLoad, "Load B", ""}, {DataSource::TimerAEnable, "Enable A", ""}, {DataSource::TimerBEnable, "Enable B", ""},
			{DataSource::TimerAReset, "Reset A", ""}, {DataSource::TimerBReset, "Reset B", ""}, {DataSource::TimerAOverflow, "Overflow A", ""}, {DataSource::TimerBOverflow, "Overflow B", ""}};
		static const Value clockValues[] = {
			{DataSource::ExternalClockRate, "Clock", ""}, {DataSource::FMClockDivider, "FM divider", ""}, {DataSource::EGClockDivider, "Envelope divider", ""},
			{DataSource::OutputClockDivider, "Output divider", ""}, {DataSource::TimerAClockDivider, "Timer A divider", ""}, {DataSource::TimerBClockDivider, "Timer B divider", ""}};
		DrawValues(device, "General", generalValues, nullptr, 2);
		ImGui::SeparatorText("Timers");
		DrawValues(device, "Timers", timerValues, nullptr, 2);
		ImGui::SeparatorText("Clocks");
		DrawValues(device, "Clocks", clockValues, nullptr, 2);
	}
};

//----------------------------------------------------------------------------------------------------------------------
class FMRegistersWindow :public FMWindow
{
public:
	FMRegistersWindow(Debugger& debugger)
	:FMWindow(debugger, "Registers", 76, 30)
	{ }

protected:
	virtual void Draw(IYM2612& device)
	{
		if (!ImGui::BeginTable("Registers", 17, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_NoPadOuterX))
		{
			return;
		}
		ImGui::TableSetupScrollFreeze(1, 1);
		ImGui::TableSetupColumn("");
		for (unsigned int i = 0; i < 16; ++i)
		{
			ImGui::TableSetupColumn(ToHex(i, 1).c_str());
		}
		ImGui::TableHeadersRow();
		ImGuiListClipper clipper;
		clipper.Begin((int)(RegisterCount / 16));
		while (clipper.Step())
		{
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted(ToHex((unsigned int)row * 16, 3).c_str());
				for (unsigned int i = 0; i < 16; ++i)
				{
					unsigned int registerNumber = ((unsigned int)row * 16) + i;
					IYM2612::RegisterDataContext context(registerNumber);
					ImGui::PushID((int)registerNumber);
					ImGui::TableNextColumn();
					DrawGenericData(device, (unsigned int)DataSource::RawRegister, &context);
					ImGui::PopID();
				}
			}
		}
		ImGui::EndTable();
	}
};

//----------------------------------------------------------------------------------------------------------------------
void AddSoundWindows(Debugger& debugger)
{
	debugger.AddWindow(new FMDebuggerWindow(debugger));
	debugger.AddWindow(new FMRegistersWindow(debugger));
}
