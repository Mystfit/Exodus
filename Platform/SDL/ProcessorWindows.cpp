// Windows for debugging the code running on either processor
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include "DataConversion/DataConversion.pkg"
#include "M68000/IM68000.h"
#include "Z80/IZ80.h"
#include <algorithm>
#include <map>
#include <stdio.h>

static const char* const ProcessorNotAvailable = "Not available";

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
class ProcessorWindow :public AddressWindow
{
public:
	ProcessorWindow(Debugger& debugger, const std::string& processorName, const std::string& name, float width, float height)
	:AddressWindow(debugger, processorName, name, width, height), _processorName(processorName)
	{ }
	virtual void ShowAddress(unsigned int) { }

protected:
	virtual void Draw()
	{
		IProcessor* processor = _debugger.GetProcessor(_processorName);
		if (processor == nullptr)
		{
			ImGui::TextDisabled("%s", ProcessorNotAvailable);
			return;
		}
		Draw(*processor);
	}
	virtual void Draw(IProcessor& processor) = 0;

	static unsigned int GetAddress(const IProcessor& processor, unsigned int address)
	{
		return address & processor.GetAddressBusMask();
	}

	// An address which shows the code there when it's clicked
	void DrawAddressLink(const IProcessor& processor, unsigned int address)
	{
		ImGui::PushID((int)address);
		if (ImGui::TextLink(ToHex(GetAddress(processor, address), processor.GetAddressBusCharWidth()).c_str()))
		{
			_debugger.ShowDisassembly(_processorName, GetAddress(processor, address));
		}
		ImGui::PopID();
	}

protected:
	std::string _processorName;
};

//----------------------------------------------------------------------------------------------------------------------
static void AddBreakpoint(IProcessor& processor, unsigned int address)
{
	IBreakpoint* breakpoint = processor.CreateBreakpoint();
	processor.LockBreakpoint(breakpoint);
	breakpoint->SetLocationConditionData1(address);
	breakpoint->SetName(breakpoint->GenerateName());
	breakpoint->SetEnabled(true);
	processor.UnlockBreakpoint(breakpoint);
}

//----------------------------------------------------------------------------------------------------------------------
// Finds the breakpoint for exactly this address
static IBreakpoint* FindBreakpoint(IProcessor& processor, unsigned int address)
{
	std::list<IBreakpoint*> breakpoints = processor.GetBreakpointList();
	for (IBreakpoint* breakpoint : breakpoints)
	{
		if ((breakpoint->GetLocationCondition() == IBreakpoint::Condition::Equal) && !breakpoint->GetLocationConditionNot() && breakpoint->PassesLocationCondition(address))
		{
			return breakpoint;
		}
	}
	return nullptr;
}

//----------------------------------------------------------------------------------------------------------------------
static void ToggleBreakpoint(IProcessor& processor, unsigned int address)
{
	IBreakpoint* breakpoint = FindBreakpoint(processor, address);
	if (breakpoint != nullptr)
	{
		processor.DeleteBreakpoint(breakpoint);
	}
	else
	{
		AddBreakpoint(processor, address);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Disassembly
//----------------------------------------------------------------------------------------------------------------------
class DisassemblyWindow :public ProcessorWindow
{
public:
	DisassemblyWindow(Debugger& debugger, const std::string& processorName)
	:ProcessorWindow(debugger, processorName, "Disassembly", 84, 34)
	{ }
	virtual bool UsesKeyboard() const { return true; }

	virtual void ShowAddress(unsigned int address)
	{
		_history.push_back(_topAddress);
		_requestedAddress = address;
		_selectedAddress = address;
		_addressRequested = true;
	}

	virtual bool HandleKeyDown(const SDL_KeyboardEvent& key)
	{
		IProcessor* processor = _debugger.GetProcessor(_processorName);
		if ((processor == nullptr) || !_debugger.GetHost().IsROMLoaded())
		{
			return false;
		}
		EmulatorHost& host = _debugger.GetHost();
		bool control = ((key.mod & SDL_KMOD_CTRL) != 0);
		bool shift = ((key.mod & SDL_KMOD_SHIFT) != 0);
		if (key.key == SDLK_F9)
		{
			ToggleBreakpoint(*processor, _selectedAddress);
			return true;
		}
		if ((key.key == SDLK_F10) && control)
		{
			host.RunTo(*processor, _selectedAddress);
			return true;
		}
		if (key.key == SDLK_F10)
		{
			host.StepOver(*processor);
			_showCurrent = true;
			return true;
		}
		if (key.key == SDLK_F11)
		{
			if (shift)
			{
				host.StepOut(*processor);
			}
			else
			{
				host.StepInto(*processor);
			}
			_showCurrent = true;
			return true;
		}
		return false;
	}

protected:
	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		EmulatorHost& host = _debugger.GetHost();
		bool loaded = host.IsROMLoaded();
		bool running = host.IsRunning();
		unsigned int currentAddress = GetAddress(processor, processor.GetCurrentPC());

		// Commands
		ImGui::BeginDisabled(!loaded);
		if (ImGui::Button(running? "Pause": " Run "))
		{
			if (running) host.Stop(); else host.Run();
		}
		ImGui::SetItemTooltip(running? "F2": "F3");
		ImGui::SameLine();
		if (ImGui::Button("Into"))
		{
			host.StepInto(processor);
			_showCurrent = true;
		}
		ImGui::SetItemTooltip("Run one instruction (F11)");
		ImGui::SameLine();
		if (ImGui::Button("Over"))
		{
			host.StepOver(processor);
			_showCurrent = true;
		}
		ImGui::SetItemTooltip("Run one instruction, and anything it calls (F10)");
		ImGui::SameLine();
		if (ImGui::Button("Out"))
		{
			host.StepOut(processor);
			_showCurrent = true;
		}
		ImGui::SetItemTooltip("Run until this routine returns (Shift+F11)");
		ImGui::EndDisabled();
		ImGui::SameLine();
		unsigned int address;
		if (EnterAddress("##Address", processor.GetAddressBusCharWidth(), address))
		{
			ShowAddress(GetAddress(processor, address));
		}
		ImGui::SameLine();
		ImGui::BeginDisabled(_history.empty());
		if (ImGui::ArrowButton("Back", ImGuiDir_Left))
		{
			_topAddress = _history.back();
			_history.pop_back();
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Back to the previous place");
		ImGui::SameLine();
		if (ImGui::Checkbox("Follow PC", &_follow))
		{
			_showCurrent = _follow;
		}

		// Find what to show. When this is following, keep the current instruction where it can be seen, without moving more than
		// it needs to.
		_running = running;
		float rowHeight = ImGui::GetTextLineHeight() + (ImGui::GetStyle().CellPadding.y * 2);
		int rowCount = std::max((int)((ImGui::GetContentRegionAvail().y / rowHeight) - 1), 1);
		if (_addressRequested)
		{
			_topAddress = GetPreviousAddress(processor, _requestedAddress, rowCount / 4);
			_addressRequested = false;
		}
		bool stopped = (currentAddress != _lastAddress) || (_wasRunning && !running);
		if (_showCurrent || (_follow && stopped && !running))
		{
			DecodeRows(processor, rowCount);
			auto current = std::find_if(_rows.begin(), _rows.end(), [currentAddress](const Row& row) { return row.address == currentAddress; });
			if ((current == _rows.end()) || ((_rows.end() - current) <= std::min(3, rowCount / 2)))
			{
				_topAddress = GetPreviousAddress(processor, currentAddress, rowCount / 4);
			}

			// Until a processor has been reset, there's nothing useful to show
			_showCurrent = ((currentAddress % processor.GetMinimumOpcodeByteSize()) != 0);
		}
		_lastAddress = currentAddress;
		_wasRunning = running;
		DecodeRows(processor, rowCount);

		if (ImGui::BeginChild("Code", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			DrawRows(processor, currentAddress);
			HandleScrolling(processor, rowCount);
		}
		ImGui::EndChild();
	}

private:
	struct Row
	{
		unsigned int address = 0;
		unsigned int size = 0;
		bool valid = false;
		std::string bytes;
		std::string opcode;
		std::string arguments;
		std::string comment;
		std::set<unsigned int> targets;
	};

private:
	static unsigned int GetInstructionSize(const IProcessor& processor, unsigned int address, OpcodeInfo& info)
	{
		unsigned int minimumSize = processor.GetMinimumOpcodeByteSize();
		bool valid = processor.GetOpcodeInfo(address, info) && info.GetIsValidOpcode();
		return valid? std::max(info.GetOpcodeSize(), minimumSize): minimumSize;
	}

	// Instructions have different sizes, so going back means finding a place to start from which leads to this address
	static unsigned int GetPreviousAddress(const IProcessor& processor, unsigned int address, int count)
	{
		unsigned int minimumSize = processor.GetMinimumOpcodeByteSize();
		address -= address % minimumSize;
		unsigned int distance = ((unsigned int)count * 5) + 20;
		unsigned int start = (address > distance)? (address - distance): (address % minimumSize);
		for (; start < address; start += minimumSize)
		{
			std::vector<unsigned int> addresses;
			unsigned int position = start;
			while (position < address)
			{
				OpcodeInfo info;
				addresses.push_back(position);
				position += GetInstructionSize(processor, position, info);
			}
			if (position == address)
			{
				return ((int)addresses.size() >= count)? ((count > 0)? addresses[addresses.size() - (size_t)count]: address): addresses.front();
			}
		}
		return address;
	}

	void DecodeRows(const IProcessor& processor, int count)
	{
		_rows.resize((size_t)count);
		unsigned int address = GetAddress(processor, _topAddress);
		for (Row& row : _rows)
		{
			OpcodeInfo info;
			row.address = address;
			row.size = GetInstructionSize(processor, address, info);
			row.valid = info.GetIsValidOpcode();
			row.bytes.clear();
			std::string data;
			for (unsigned int i = 0; i < row.size; ++i)
			{
				data += ToHex(processor.GetMemorySpaceByte(GetAddress(processor, address + i)), 2);
				row.bytes += data.substr(data.size() - 2);
				if ((i % 2) == 1)
				{
					row.bytes += ' ';
				}
			}
			row.opcode = row.valid? UTF16ToUTF8(info.GetOpcodeNameDisassembly()): ((row.size == 1)? "db": "dc.w");
			row.arguments = row.valid? UTF16ToUTF8(info.GetOpcodeArgumentsDisassembly()): ("$" + data);
			row.comment = row.valid? UTF16ToUTF8(info.GetDisassemblyComment()): "";
			row.targets = row.valid? info.GetLabelTargetLocations().Get(): std::set<unsigned int>();
			address = GetAddress(processor, address + row.size);
		}
	}

	void DrawRows(IProcessor& processor, unsigned int currentAddress)
	{
		if (!ImGui::BeginTable("Rows", 6, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoPadOuterX))
		{
			return;
		}
		unsigned int digits = processor.GetAddressBusCharWidth();
		ImGui::TableSetupColumn("##Breakpoint", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, ImGui::GetTextLineHeight());
		ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(std::max(digits, 7u)));
		ImGui::TableSetupColumn("Data", ImGuiTableColumnFlags_WidthFixed, GetTextWidth((digits > 4)? 14: 11));
		ImGui::TableSetupColumn("Opcode", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(9));
		ImGui::TableSetupColumn("Arguments", ImGuiTableColumnFlags_WidthStretch, 2.0f);
		ImGui::TableSetupColumn("Comment", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableHeadersRow();
		std::vector<IBreakpoint*> breakpoints;
		{
			std::list<IBreakpoint*> list = processor.GetBreakpointList();
			breakpoints.assign(list.begin(), list.end());
		}
		for (const Row& row : _rows)
		{
			ImGui::PushID((int)row.address);
			ImGui::TableNextRow();
			IBreakpoint* breakpoint = nullptr;
			for (IBreakpoint* entry : breakpoints)
			{
				if (entry->PassesLocationCondition(row.address) && ((breakpoint == nullptr) || entry->GetEnabled()))
				{
					breakpoint = entry;
				}
			}
			bool enabled = (breakpoint != nullptr) && breakpoint->GetEnabled();
			if ((row.address == currentAddress) && !_running)
			{
				ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, CurrentRowColor);
			}
			else if (enabled)
			{
				ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, BreakpointRowColor);
			}

			// Clicking on the left adds or removes a breakpoint
			ImGui::TableNextColumn();
			ImVec2 position = ImGui::GetCursorScreenPos();
			float size = ImGui::GetTextLineHeight();
			if (ImGui::InvisibleButton("Breakpoint", ImVec2(size, size)))
			{
				ToggleBreakpoint(processor, row.address);
				ImGui::PopID();
				break;
			}
			ImVec2 centre(position.x + (size * 0.5f), position.y + (size * 0.5f));
			if (enabled)
			{
				ImGui::GetWindowDrawList()->AddCircleFilled(centre, size * 0.35f, BreakpointColor);
			}
			else if ((breakpoint != nullptr) || ImGui::IsItemHovered())
			{
				ImGui::GetWindowDrawList()->AddCircle(centre, size * 0.35f, BreakpointColor);
			}
			if ((row.address == currentAddress) && !_running)
			{
				ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(centre.x - (size * 0.2f), centre.y - (size * 0.3f)), ImVec2(centre.x + (size * 0.35f), centre.y), ImVec2(centre.x - (size * 0.2f), centre.y + (size * 0.3f)), CurrentMarkerColor);
			}

			ImGui::TableNextColumn();
			if (ImGui::Selectable(ToHex(row.address, digits).c_str(), row.address == _selectedAddress, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
			{
				_selectedAddress = row.address;
				if (ImGui::GetIO().KeyCtrl && ImGui::GetIO().KeyShift)
				{
					if (breakpoint != nullptr)
					{
						breakpoint->SetEnabled(!enabled);
					}
				}
				else if (ImGui::GetIO().KeyCtrl)
				{
					ToggleBreakpoint(processor, row.address);
					ImGui::PopID();
					break;
				}
			}
			if (ImGui::BeginPopupContextItem("Menu"))
			{
				_selectedAddress = row.address;
				DrawRowMenu(processor, row, breakpoint);
				ImGui::EndPopup();
			}
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%s", row.bytes.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(row.opcode.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(row.arguments.c_str());
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%s", row.comment.c_str());
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	void DrawRowMenu(IProcessor& processor, const Row& row, IBreakpoint* breakpoint)
	{
		// Breakpoints may be deleted by these, so don't use the pointer afterwards
		unsigned int digits = processor.GetAddressBusCharWidth();
		if (ImGui::MenuItem("Run to Here", "Ctrl+F10", false, _debugger.GetHost().IsROMLoaded()))
		{
			_debugger.GetHost().RunTo(processor, row.address);
		}
		if (ImGui::MenuItem("Set PC to Here"))
		{
			_debugger.GetHost().Stop();
			if (IM68000* m68000 = dynamic_cast<IM68000*>(&processor)) m68000->SetPC(row.address);
			if (IZ80* z80 = dynamic_cast<IZ80*>(&processor)) z80->SetPC(row.address);
		}
		ImGui::Separator();
		if ((breakpoint != nullptr) && ImGui::MenuItem("Enable Breakpoint", nullptr, breakpoint->GetEnabled()))
		{
			breakpoint->SetEnabled(!breakpoint->GetEnabled());
		}
		if (ImGui::MenuItem((FindBreakpoint(processor, row.address) != nullptr)? "Remove Breakpoint": "Add Breakpoint", "F9"))
		{
			ToggleBreakpoint(processor, row.address);
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Show Memory"))
		{
			_debugger.ShowProcessorMemory(_processorName, row.address);
		}
		for (unsigned int target : row.targets)
		{
			std::string address = ToHex(GetAddress(processor, target), digits);
			if (ImGui::MenuItem(("Show Code at " + address).c_str()))
			{
				ShowAddress(GetAddress(processor, target));
			}
			if (ImGui::MenuItem(("Show Memory at " + address).c_str()))
			{
				_debugger.ShowProcessorMemory(_processorName, GetAddress(processor, target));
			}
		}
	}

	void HandleScrolling(const IProcessor& processor, int rowCount)
	{
		int distance = 0;
		if (ImGui::IsWindowHovered())
		{
			_wheel += ImGui::GetIO().MouseWheel * 3.0f;
			distance = -(int)_wheel;
			_wheel += (float)distance;
		}
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput)
		{
			distance += ImGui::IsKeyPressed(ImGuiKey_PageDown)? (rowCount - 1): 0;
			distance -= ImGui::IsKeyPressed(ImGuiKey_PageUp)? (rowCount - 1): 0;

			// The arrows move the selected row, and the view when it reaches the edge
			int direction = (ImGui::IsKeyPressed(ImGuiKey_DownArrow)? 1: 0) - (ImGui::IsKeyPressed(ImGuiKey_UpArrow)? 1: 0);
			auto selected = std::find_if(_rows.begin(), _rows.end(), [this](const Row& row) { return row.address == _selectedAddress; });
			if ((direction != 0) && (selected == _rows.end()))
			{
				_selectedAddress = _rows.front().address;
			}
			else if (direction > 0)
			{
				_selectedAddress = GetAddress(processor, selected->address + selected->size);
				distance += ((_rows.end() - selected) <= 2)? 1: 0;
			}
			else if (direction < 0)
			{
				_selectedAddress = GetPreviousAddress(processor, selected->address, 1);
				distance -= (selected == _rows.begin())? 1: 0;
			}
		}
		if (distance > 0)
		{
			const Row& row = _rows[std::min((size_t)distance, _rows.size() - 1)];
			_topAddress = (row.address >= _topAddress)? row.address: _topAddress;
		}
		else if (distance < 0)
		{
			_topAddress = GetPreviousAddress(processor, _topAddress, -distance);
		}
	}

private:
	std::vector<Row> _rows;
	std::vector<unsigned int> _history;
	unsigned int _topAddress = 0;
	unsigned int _selectedAddress = 0;
	unsigned int _requestedAddress = 0;
	unsigned int _lastAddress = 0;
	bool _addressRequested = false;
	bool _showCurrent = true;
	bool _follow = true;
	bool _running = false;
	bool _wasRunning = false;
	float _wheel = 0;
};

//----------------------------------------------------------------------------------------------------------------------
// Breakpoints and watchpoints
//----------------------------------------------------------------------------------------------------------------------
// Conditions have a different type for each of these, but the values are the same
static const char* const ConditionNames[] = {"=", ">", "<", "> and <"};

struct ConditionValues
{
	bool isNot;
	int condition;
	unsigned int data1;
	unsigned int data2;
};

static bool EditCondition(const char* id, ConditionValues& values, unsigned int digits)
{
	ImGui::PushID(id);
	bool changed = ImGui::Checkbox("Not", &values.isNot);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(GetEditWidth(11));
	changed |= ImGui::Combo("##Condition", &values.condition, ConditionNames, IM_ARRAYSIZE(ConditionNames));
	ImGui::SameLine();
	changed |= EditHex("##Data1", values.data1, digits, values.data1);
	if (values.condition == 3)
	{
		ImGui::SameLine();
		changed |= EditHex("##Data2", values.data2, digits, values.data2);
	}
	ImGui::PopID();
	return changed;
}

//----------------------------------------------------------------------------------------------------------------------
// The parts which breakpoints and watchpoints have in common. T is the interface for one of them.
template<class T>
class PointWindow :public ProcessorWindow
{
public:
	using ProcessorWindow::ProcessorWindow;

protected:
	virtual std::list<T*> GetPoints(IProcessor& processor) const = 0;
	virtual T* Create(IProcessor& processor) const = 0;
	virtual void Delete(IProcessor& processor, T* point) const = 0;
	virtual void Lock(IProcessor& processor, T* point, bool state) const = 0;
	virtual void DrawExtraSettings(IProcessor& processor, T& point) = 0;
	virtual std::string GetDescription(const T& point) const = 0;
	virtual void DrawAddressHelp() const { }

	// Changes to a point have to be made while it's locked, so that it isn't used in between them
	template<class F> void Change(IProcessor& processor, T& point, const F& function)
	{
		bool generatedName = (point.GetName().Get() == point.GenerateName().Get());
		Lock(processor, &point, true);
		function();
		if (generatedName)
		{
			point.SetName(point.GenerateName());
		}
		Lock(processor, &point, false);
	}

	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		unsigned int digits = processor.GetAddressBusCharWidth();
		std::list<T*> points = GetPoints(processor);
		char buffer[16] = "";
		ImGui::SetNextItemWidth(GetEditWidth(12));
		if (ImGui::InputTextWithHint("##Add", "Add address", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal) && (buffer[0] != '\0'))
		{
			T* point = Create(processor);
			Change(processor, *point, [&]()
			{
				point->SetLocationConditionData1(GetAddress(processor, (unsigned int)strtoul(buffer, nullptr, 16)));
				point->SetName(point->GenerateName());
				point->SetEnabled(true);
			});
			_selected = point;
			points = GetPoints(processor);
		}
		ImGui::SameLine();
		if (ImGui::Button("Enable All"))
		{
			for (T* point : points) point->SetEnabled(true);
		}
		ImGui::SameLine();
		if (ImGui::Button("Disable All"))
		{
			for (T* point : points) point->SetEnabled(false);
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete All"))
		{
			for (T* point : points) Delete(processor, point);
			points.clear();
		}

		T* deletedPoint = nullptr;
		if (ImGui::BeginTable("Points", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 8)))
		{
			ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(12));
			ImGui::TableSetupColumn("Hits", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(8));
			ImGui::TableSetupColumn("##Delete", ImGuiTableColumnFlags_WidthFixed, GetEditWidth(6));
			ImGui::TableHeadersRow();
			for (T* point : points)
			{
				ImGui::PushID(point);
				ImGui::TableNextColumn();
				bool enabled = point->GetEnabled();
				if (ImGui::Checkbox("##Enabled", &enabled))
				{
					point->SetEnabled(enabled);
				}
				ImGui::TableNextColumn();
				if (ImGui::Selectable(UTF16ToUTF8(point->GetName()).c_str(), point == _selected, ImGuiSelectableFlags_AllowDoubleClick))
				{
					_selected = point;
					if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
					{
						ShowPoint(processor, *point);
					}
				}
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(GetDescription(*point).c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%u", point->GetHitCounter());
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("Delete"))
				{
					deletedPoint = point;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (deletedPoint != nullptr)
		{
			Delete(processor, deletedPoint);
			points.remove(deletedPoint);
		}

		// Other windows can delete these too, so check that it still exists
		if (std::find(points.begin(), points.end(), _selected) == points.end())
		{
			ImGui::TextDisabled("Select one to change it");
			return;
		}
		T& point = *_selected;
		ImGui::PushID(&point);
		std::string name;
		if (EditText("Name", GetEditWidth(24), UTF16ToUTF8(point.GetName()), name))
		{
			Change(processor, point, [&]() { point.SetName(UTF8ToUTF16(name)); });
		}
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Address");
		DrawAddressHelp();
		ImGui::SameLine();
		ConditionValues location = {point.GetLocationConditionNot(), (int)point.GetLocationCondition(), point.GetLocationConditionData1(), point.GetLocationConditionData2()};
		if (EditCondition("Location", location, digits))
		{
			Change(processor, point, [&]()
			{
				point.SetLocationConditionNot(location.isNot);
				point.SetLocationCondition((typename T::Condition)location.condition);
				point.SetLocationConditionData1(location.data1);
				point.SetLocationConditionData2(location.data2);
			});
		}
		unsigned int mask;
		ImGui::SameLine();
		if (EditHex("Mask", point.GetLocationMask(), digits, mask))
		{
			Change(processor, point, [&]() { point.SetLocationMask(mask); });
		}
		DrawExtraSettings(processor, point);
		bool state = point.GetBreakEvent();
		if (ImGui::Checkbox("Stop", &state))
		{
			Change(processor, point, [&]() { point.SetBreakEvent(state); });
		}
		ImGui::SameLine();
		state = point.GetLogEvent();
		if (ImGui::Checkbox("Add to event log", &state))
		{
			Change(processor, point, [&]() { point.SetLogEvent(state); });
		}
		state = point.GetBreakOnCounter();
		if (ImGui::Checkbox("Only every", &state))
		{
			Change(processor, point, [&]() { point.SetBreakOnCounter(state); });
		}
		ImGui::SameLine();
		unsigned int count;
		if (EditDecimal("hits", point.GetBreakCounter(), 6, count))
		{
			Change(processor, point, [&]() { point.SetBreakCounter(count); });
		}
		ImGui::SameLine();
		if (ImGui::Button("Reset Hits"))
		{
			Change(processor, point, [&]() { point.SetHitCounter(0); });
		}
		ImGui::PopID();
	}

	virtual void ShowPoint(IProcessor& processor, const T& point)
	{
		_debugger.ShowDisassembly(_processorName, GetAddress(processor, point.GetLocationConditionData1()));
	}

private:
	T* _selected = nullptr;
};

//----------------------------------------------------------------------------------------------------------------------
class BreakpointsWindow :public PointWindow<IBreakpoint>
{
public:
	BreakpointsWindow(Debugger& debugger, const std::string& processorName)
	:PointWindow(debugger, processorName, "Breakpoints", 66, 20)
	{ }

protected:
	virtual std::list<IBreakpoint*> GetPoints(IProcessor& processor) const { return processor.GetBreakpointList(); }
	virtual IBreakpoint* Create(IProcessor& processor) const { return processor.CreateBreakpoint(); }
	virtual void Delete(IProcessor& processor, IBreakpoint* point) const { processor.DeleteBreakpoint(point); }
	virtual void Lock(IProcessor& processor, IBreakpoint* point, bool state) const { if (state) processor.LockBreakpoint(point); else processor.UnlockBreakpoint(point); }
	virtual void DrawExtraSettings(IProcessor&, IBreakpoint&) { }
	virtual std::string GetDescription(const IBreakpoint& point) const { return point.GetBreakEvent()? "Stop": (point.GetLogEvent()? "Log": "Count"); }
};

//----------------------------------------------------------------------------------------------------------------------
class WatchpointsWindow :public PointWindow<IWatchpoint>
{
public:
	WatchpointsWindow(Debugger& debugger, const std::string& processorName)
	:PointWindow(debugger, processorName, "Watchpoints", 66, 24)
	{ }

protected:
	virtual std::list<IWatchpoint*> GetPoints(IProcessor& processor) const { return processor.GetWatchpointList(); }
	virtual IWatchpoint* Create(IProcessor& processor) const { return processor.CreateWatchpoint(); }
	virtual void Delete(IProcessor& processor, IWatchpoint* point) const { processor.DeleteWatchpoint(point); }
	virtual void Lock(IProcessor& processor, IWatchpoint* point, bool state) const { if (state) processor.LockWatchpoint(point); else processor.UnlockWatchpoint(point); }

	virtual void DrawExtraSettings(IProcessor& processor, IWatchpoint& point)
	{
		unsigned int digits = processor.GetDataBusCharWidth();
		bool state = point.GetOnRead();
		if (ImGui::Checkbox("Read", &state))
		{
			Change(processor, point, [&]() { point.SetOnRead(state); });
		}
		ImGui::SameLine(GetEditWidth(10));
		state = point.GetReadConditionEnabled();
		if (ImGui::Checkbox("Only if the value is##Read", &state))
		{
			Change(processor, point, [&]() { point.SetReadConditionEnabled(state); });
		}
		ConditionValues condition = {point.GetReadConditionNot(), (int)point.GetReadCondition(), point.GetReadConditionData1(), point.GetReadConditionData2()};
		ImGui::SameLine();
		if (EditCondition("ReadCondition", condition, digits))
		{
			Change(processor, point, [&]()
			{
				point.SetReadConditionNot(condition.isNot);
				point.SetReadCondition((IWatchpoint::Condition)condition.condition);
				point.SetReadConditionData1(condition.data1);
				point.SetReadConditionData2(condition.data2);
			});
		}

		state = point.GetOnWrite();
		if (ImGui::Checkbox("Write", &state))
		{
			Change(processor, point, [&]() { point.SetOnWrite(state); });
		}
		ImGui::SameLine(GetEditWidth(10));
		state = point.GetWriteConditionEnabled();
		if (ImGui::Checkbox("Only if the value is##Write", &state))
		{
			Change(processor, point, [&]() { point.SetWriteConditionEnabled(state); });
		}
		condition = {point.GetWriteConditionNot(), (int)point.GetWriteCondition(), point.GetWriteConditionData1(), point.GetWriteConditionData2()};
		ImGui::SameLine();
		if (EditCondition("WriteCondition", condition, digits))
		{
			Change(processor, point, [&]()
			{
				point.SetWriteConditionNot(condition.isNot);
				point.SetWriteCondition((IWatchpoint::Condition)condition.condition);
				point.SetWriteConditionData1(condition.data1);
				point.SetWriteConditionData2(condition.data2);
			});
		}
	}

	virtual void DrawAddressHelp() const
	{
		ImGui::SetItemTooltip("This is where an access starts. For example, writing a long to FF0064 also changes FF0066,\nbut only counts as FF0064. Use a range to find out what changes something.");
	}

	virtual std::string GetDescription(const IWatchpoint& point) const
	{
		return (point.GetOnRead() && point.GetOnWrite())? "Read, write": (point.GetOnRead()? "Read": (point.GetOnWrite()? "Write": "Nothing"));
	}

	virtual void ShowPoint(IProcessor& processor, const IWatchpoint& point)
	{
		_debugger.ShowProcessorMemory(_processorName, GetAddress(processor, point.GetLocationConditionData1()));
	}
};

//----------------------------------------------------------------------------------------------------------------------
// Call stack and trace
//----------------------------------------------------------------------------------------------------------------------
class CallStackWindow :public ProcessorWindow
{
public:
	CallStackWindow(Debugger& debugger, const std::string& processorName)
	:ProcessorWindow(debugger, processorName, "Call Stack", 60, 18)
	{ }

protected:
	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		bool disassemble = processor.GetCallStackDisassemble();
		if (ImGui::Checkbox("Show instructions", &disassemble))
		{
			processor.SetCallStackDisassemble(disassemble);
		}
		ImGui::SetItemTooltip("This applies to calls which are made after it's changed");
		ImGui::SameLine();
		if (ImGui::Button("Clear"))
		{
			processor.ClearCallStack();
		}
		if (ImGui::BeginTable("Calls", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Called from", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(12));
			ImGui::TableSetupColumn("Routine", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(10));
			ImGui::TableSetupColumn("Returns to", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(11));
			ImGui::TableSetupColumn("Instruction", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableHeadersRow();
			std::list<IProcessor::CallStackEntry> entries = processor.GetCallStack();
			int row = 0;
			for (const IProcessor::CallStackEntry& entry : entries)
			{
				ImGui::PushID(row++);
				ImGui::TableNextColumn();
				DrawAddressLink(processor, entry.sourceAddress);
				ImGui::TableNextColumn();
				ImGui::PushID("Target");
				DrawAddressLink(processor, entry.targetAddress);
				ImGui::PopID();
				ImGui::TableNextColumn();
				ImGui::PushID("Return");
				DrawAddressLink(processor, entry.returnAddress);
				ImGui::PopID();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(UTF16ToUTF8(entry.disassembly).c_str());
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
	}
};

//----------------------------------------------------------------------------------------------------------------------
class TraceWindow :public ProcessorWindow
{
public:
	TraceWindow(Debugger& debugger, const std::string& processorName)
	:ProcessorWindow(debugger, processorName, "Trace", 80, 26)
	{ }

protected:
	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		bool enabled = processor.GetTraceEnabled();
		if (ImGui::Checkbox("Record", &enabled))
		{
			processor.SetTraceEnabled(enabled);
		}
		ImGui::SameLine();
		bool disassemble = processor.GetTraceDisassemble();
		if (ImGui::Checkbox("Show instructions", &disassemble))
		{
			processor.SetTraceDisassemble(disassemble);
		}
		ImGui::SetItemTooltip("Without these, recording slows the game down less");
		ImGui::SameLine();
		unsigned int length;
		if (EditDecimal("entries", processor.GetTraceLength(), 7, length))
		{
			processor.SetTraceLength(std::min(length, 100000u));
			_updateTime = 0;
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear"))
		{
			processor.ClearTraceLog();
			_updateTime = 0;
		}
		bool logToFile = processor.IsTraceFileLoggingEnabled();
		if (ImGui::Checkbox("Write to", &logToFile))
		{
			processor.SetTraceFileLoggingEnabled(logToFile);
		}
		ImGui::SameLine();
		std::string path;
		if (EditText("##Path", -1.0f, UTF16ToUTF8(processor.GetTraceLoggingFilePath()), path))
		{
			processor.SetTraceLoggingFilePath(UTF8ToUTF16(path));
		}

		// This is copied each time, so don't do it for every frame
		Uint64 time = SDL_GetTicks();
		unsigned int token = processor.GetTraceLogLastModifiedToken();
		if (((token != _token) && ((time - _updateTime) > 100)) || (_updateTime == 0))
		{
			_entries = processor.GetTraceLog();
			_token = token;
			_updateTime = time;
			_updated = true;
		}
		if (ImGui::BeginTable("Entries", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(8));
			ImGui::TableSetupColumn("Instruction", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Cycle", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(12));
			ImGui::TableSetupColumn("Time (us)", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(16));
			ImGui::TableHeadersRow();
			ImGuiListClipper clipper;
			clipper.Begin((int)_entries.size());
			while (clipper.Step())
			{
				for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
				{
					const IProcessor::TraceLogEntry& entry = _entries[(size_t)i];
					ImGui::PushID(i);
					ImGui::TableNextColumn();
					DrawAddressLink(processor, entry.address);
					ImGui::TableNextColumn();
					ImGui::Text("%-8s %s", UTF16ToUTF8(entry.disassemblyOpcode).c_str(), UTF16ToUTF8(entry.disassemblyArgs).c_str());
					if (!entry.disassemblyComment.empty())
					{
						ImGui::SameLine();
						ImGui::TextDisabled("%s", UTF16ToUTF8(entry.disassemblyComment).c_str());
					}
					ImGui::TableNextColumn();
					ImGui::Text("%llu", (unsigned long long)entry.currentCycle);
					ImGui::TableNextColumn();
					ImGui::Text("%.3f", entry.currentTime / 1000.0);
					ImGui::PopID();
				}
			}

			// The newest is at the end
			if (_updated)
			{
				ImGui::SetScrollY(ImGui::GetScrollMaxY() + ImGui::GetTextLineHeightWithSpacing());
				_updated = false;
			}
			ImGui::EndTable();
		}
	}

private:
	std::vector<IProcessor::TraceLogEntry> _entries;
	unsigned int _token = 0;
	Uint64 _updateTime = 0;
	bool _updated = false;
};

//----------------------------------------------------------------------------------------------------------------------
// Exceptions for the 68000
//----------------------------------------------------------------------------------------------------------------------
class ExceptionsWindow :public ProcessorWindow
{
public:
	ExceptionsWindow(Debugger& debugger, const std::string& processorName)
	:ProcessorWindow(debugger, processorName, "Exceptions", 64, 26)
	{ }

protected:
	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		IM68000& m68000 = dynamic_cast<IM68000&>(processor);
		bool state = m68000.GetBreakOnAllExceptions();
		if (ImGui::Checkbox("Stop at everything", &state)) m68000.SetBreakOnAllExceptions(state);
		ImGui::SameLine();
		state = m68000.GetLogAllExceptions();
		if (ImGui::Checkbox("Log everything", &state)) m68000.SetLogAllExceptions(state);
		ImGui::SameLine();
		state = m68000.GetDisableAllExceptions();
		if (ImGui::Checkbox("Ignore everything", &state)) m68000.SetDisableAllExceptions(state);
		ImGui::SameLine();
		ImGui::Checkbox("Show unused", &_showUnused);

		// The core only keeps a list of the ones with a setting
		std::list<IM68000::ExceptionDebuggingEntry> entries = m68000.GetExceptionDebugEntries();
		std::map<unsigned int, IM68000::ExceptionDebuggingEntry> entriesByVector;
		for (const IM68000::ExceptionDebuggingEntry& entry : entries)
		{
			entriesByVector[(unsigned int)entry.vectorNumber] = entry;
		}
		bool changed = false;
		if (ImGui::BeginTable("Exceptions", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY))
		{
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableSetupColumn("Vector", ImGuiTableColumnFlags_WidthFixed, GetTextWidth(8));
			ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Stop", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("Log", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("Ignore", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("##Trigger", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();
			for (unsigned int i = 0; i < 0x40; ++i)
			{
				bool unused = (i == 1) || ((i >= 0x0C) && (i <= 0x0E)) || ((i >= 0x10) && (i <= 0x17)) || (i >= 0x30);
				if (unused && !_showUnused)
				{
					continue;
				}
				IM68000::Exceptions vector = (IM68000::Exceptions)i;
				auto existingEntry = entriesByVector.find(i);
				IM68000::ExceptionDebuggingEntry entry;
				if (existingEntry != entriesByVector.end())
				{
					entry = existingEntry->second;
				}
				entry.vectorNumber = vector;
				ImGui::PushID((int)i);
				ImGui::TableNextColumn();
				ImGui::AlignTextToFramePadding();
				DrawAddressLink(processor, ReadLong(processor, i * 4));
				ImGui::SetItemTooltip("Vector %02X, at %06X", i, i * 4);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(UTF16ToUTF8(m68000.GetExceptionName(vector)).c_str());
				ImGui::TableNextColumn();
				bool entryChanged = ImGui::Checkbox("##Stop", &entry.enableBreak);
				ImGui::TableNextColumn();
				entryChanged |= ImGui::Checkbox("##Log", &entry.enableLogging);
				ImGui::TableNextColumn();
				entryChanged |= ImGui::Checkbox("##Ignore", &entry.disable);
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("Trigger"))
				{
					m68000.TriggerException(vector);
				}
				if (entryChanged)
				{
					entriesByVector[i] = entry;
					changed = true;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (changed)
		{
			entries.clear();
			for (const auto& entry : entriesByVector)
			{
				if (entry.second.enableBreak || entry.second.enableLogging || entry.second.disable)
				{
					entries.push_back(entry.second);
				}
			}
			m68000.SetExceptionDebugEntries(entries);
		}
	}

private:
	static unsigned int ReadLong(const IProcessor& processor, unsigned int address)
	{
		unsigned int value = 0;
		for (unsigned int i = 0; i < 4; ++i)
		{
			value = (value << 8) | (processor.GetMemorySpaceByte(address + i) & 0xFF);
		}
		return value;
	}

private:
	bool _showUnused = false;
};

//----------------------------------------------------------------------------------------------------------------------
// Active disassembly
//----------------------------------------------------------------------------------------------------------------------
class ActiveDisassemblyWindow :public ProcessorWindow
{
public:
	ActiveDisassemblyWindow(Debugger& debugger, const std::string& processorName)
	:ProcessorWindow(debugger, processorName, "Active Disassembly", 66, 30)
	{ }

protected:
	using ProcessorWindow::Draw;
	virtual void Draw(IProcessor& processor)
	{
		unsigned int digits = processor.GetAddressBusCharWidth();
		unsigned int value;
		ImGui::TextWrapped("This records which parts of memory are used as code and data while the game runs, and uses it to write a disassembly which can be assembled again.");

		ImGui::SeparatorText("1. Record");
		if (EditHex("to##Start", processor.GetActiveDisassemblyStartLocation(), digits, value)) processor.SetActiveDisassemblyStartLocation(value);
		ImGui::SameLine();
		if (EditHex("##End", processor.GetActiveDisassemblyEndLocation(), digits, value)) processor.SetActiveDisassemblyEndLocation(value);
		ImGui::SameLine();
		bool enabled = processor.ActiveDisassemblyEnabled();
		if (ImGui::Button(enabled? "Stop": "Record"))
		{
			// This replaces what the processor is using, so it can't be running
			WhileStopped([&]() { if (enabled) processor.DisableActiveDisassembly(); else processor.EnableActiveDisassembly(); });
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear"))
		{
			WhileStopped([&]() { processor.ClearActiveDisassembly(); });
		}
		ImGui::Text("%u items recorded", processor.GetActiveDisassemblyRecordedItemCount());

		ImGui::SeparatorText("2. Analyse");
		if (EditHex("to##AnalysisStart", processor.GetActiveDisassemblyAnalysisStartLocation(), digits, value)) processor.SetActiveDisassemblyAnalysisStartLocation(value);
		ImGui::SameLine();
		if (EditHex("##AnalysisEnd", processor.GetActiveDisassemblyAnalysisEndLocation(), digits, value)) processor.SetActiveDisassemblyAnalysisEndLocation(value);
		ImGui::SameLine();
		if (ImGui::Button("Analyse"))
		{
			WhileStopped([&]() { _message = processor.PerformActiveDisassemblyAnalysis()? "Finished": "The analysis failed"; });
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear##Analysis"))
		{
			WhileStopped([&]() { processor.ClearActiveDisassemblyAnalysis(); });
			_message.clear();
		}
		if (!_message.empty())
		{
			ImGui::SameLine();
			ImGui::TextUnformatted(_message.c_str());
		}
		if (ImGui::BeginTable("Counts", 5, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit))
		{
			for (const char* title : {"", "Code", "Offsets", "Data", "Labels"})
			{
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(title);
			}
			const unsigned int counts[2][4] = {
				{processor.GetActiveDisassemblyAnalysisCodeEntryCount(), processor.GetActiveDisassemblyAnalysisOffsetEntryCount(), processor.GetActiveDisassemblyAnalysisDataEntryCount(), processor.GetActiveDisassemblyAnalysisLabelEntryCount()},
				{processor.GetActiveDisassemblyAnalysisPredictedCodeEntryCount(), processor.GetActiveDisassemblyAnalysisPredictedOffsetEntryCount(), processor.GetActiveDisassemblyAnalysisPredictedDataEntryCount(), processor.GetActiveDisassemblyAnalysisPredictedLabelEntryCount()}};
			for (int row = 0; row < 2; ++row)
			{
				ImGui::TableNextColumn();
				ImGui::TextUnformatted((row == 0)? "Found": "Predicted");
				for (unsigned int count : counts[row])
				{
					ImGui::TableNextColumn();
					ImGui::Text("%u", count);
				}
			}
			ImGui::EndTable();
		}
		if (ImGui::TreeNode("Settings"))
		{
			DrawSettings(processor);
			ImGui::TreePop();
		}

		ImGui::SeparatorText("3. Save");
		if (ImGui::Button("Assembly...")) Export("Assembly", "asm", &IProcessor::ActiveDisassemblyExportAnalysisToASMFile);
		ImGui::SameLine();
		if (ImGui::Button("Text...")) Export("Text", "txt", &IProcessor::ActiveDisassemblyExportAnalysisToTextFile);
		ImGui::SameLine();
		if (ImGui::Button("IDC script...")) Export("IDC script", "idc", &IProcessor::ActiveDisassemblyExportAnalysisToIDCFile);
		if (!_exportMessage.empty())
		{
			ImGui::TextWrapped("%s", _exportMessage.c_str());
		}
	}

private:
	typedef bool (IProcessor::*ExportFunction)(const Marshal::In<std::wstring>&) const;

	template<class F> void WhileStopped(const F& function)
	{
		EmulatorHost& host = _debugger.GetHost();
		bool running = host.IsRunning();
		host.Stop();
		function();
		if (running)
		{
			host.Run();
		}
	}

	void Export(const char* description, const char* extension, ExportFunction function)
	{
		std::string fileExtension = std::string(".") + extension;
		_debugger.ChooseFile(true, {{description, extension}}, "", [this, fileExtension, function](const std::string& chosenPath)
		{
			// Not every desktop adds the extension
			std::string path = chosenPath;
			if (path.find('.', path.find_last_of('/') + 1) == std::string::npos)
			{
				path += fileExtension;
			}
			IProcessor* processor = _debugger.GetProcessor(_processorName);
			bool saved = false;
			if (processor != nullptr)
			{
				WhileStopped([&]() { saved = (processor->*function)(UTF8ToUTF16(path)); });
			}
			_exportMessage = (saved? "Saved ": "Could not save ") + path;
		});
	}

	static void DrawSettings(IProcessor& processor)
	{
		struct Option { const char* name; bool (IProcessor::*get)() const; void (IProcessor::*set)(bool); };
		static const Option options[] = {
			{"Code", &IProcessor::GetActiveDisassemblyAnalyzeCode, &IProcessor::SetActiveDisassemblyAnalyzeCode},
			{"Data", &IProcessor::GetActiveDisassemblyAnalyzeData, &IProcessor::SetActiveDisassemblyAnalyzeData},
			{"Code offsets", &IProcessor::GetActiveDisassemblyAnalyzeCodeOffsets, &IProcessor::SetActiveDisassemblyAnalyzeCodeOffsets},
			{"Data offsets", &IProcessor::GetActiveDisassemblyAnalyzeDataOffsets, &IProcessor::SetActiveDisassemblyAnalyzeDataOffsets},
			{"Predicted arrays", &IProcessor::GetActiveDisassemblyAnalyzePredictedArrays, &IProcessor::SetActiveDisassemblyAnalyzePredictedArrays},
			{"Predicted jump tables", &IProcessor::GetActiveDisassemblyAnalyzePredictedJumpTables, &IProcessor::SetActiveDisassemblyAnalyzePredictedJumpTables},
			{"Explore code paths", &IProcessor::GetActiveDisassemblyExploreCodePaths, &IProcessor::SetActiveDisassemblyExploreCodePaths},
			{"Use labels", &IProcessor::GetActiveDisassemblyPerformLabelSubstitution, &IProcessor::SetActiveDisassemblyPerformLabelSubstitution},
			{"Detect offsets", &IProcessor::GetActiveDisassemblyDetectOffsets, &IProcessor::SetActiveDisassemblyDetectOffsets},
			{"Detect jump tables", &IProcessor::GetActiveDisassemblyDetectJumpTables, &IProcessor::SetActiveDisassemblyDetectJumpTables},
			{"Detect data", &IProcessor::GetActiveDisassemblyDetectData, &IProcessor::SetActiveDisassemblyDetectData},
			{"Detect data arrays", &IProcessor::GetActiveDisassemblyDetectDataArrays, &IProcessor::SetActiveDisassemblyDetectDataArrays},
			{"Detect text", &IProcessor::GetActiveDisassemblyDetectTextData, &IProcessor::SetActiveDisassemblyDetectTextData}};
		if (ImGui::BeginTable("Options", 3, ImGuiTableFlags_SizingFixedFit))
		{
			for (const Option& option : options)
			{
				ImGui::TableNextColumn();
				bool state = (processor.*option.get)();
				if (ImGui::Checkbox(option.name, &state))
				{
					(processor.*option.set)(state);
				}
			}
			ImGui::EndTable();
		}
		unsigned int value;
		if (EditDecimal("Fewest entries in an array", processor.GetActiveDisassemblyMinimumArrayEntryCount(), 6, value)) processor.SetActiveDisassemblyMinimumArrayEntryCount(value);
		if (EditDecimal("Largest gap in an offset array", processor.GetActiveDisassemblyOffsetArrayDistanceTolerance(), 6, value)) processor.SetActiveDisassemblyOffsetArrayDistanceTolerance(value);
		if (EditDecimal("Largest gap in a jump table", processor.GetActiveDisassemblyJumpTableDistanceTolerance(), 6, value)) processor.SetActiveDisassemblyJumpTableDistanceTolerance(value);
		double tolerance = processor.GetActiveDisassemblyOffsetArrayIncreaseTolerance();
		ImGui::SetNextItemWidth(GetEditWidth(6));
		if (ImGui::InputDouble("Offset array increase tolerance", &tolerance, 0, 0, "%.3g"))
		{
			processor.SetActiveDisassemblyOffsetArrayIncreaseTolerance(tolerance);
		}
	}

private:
	std::string _message;
	std::string _exportMessage;
};

//----------------------------------------------------------------------------------------------------------------------
void AddProcessorWindows(Debugger& debugger, IProcessor& processor, const std::string& name)
{
	debugger.AddWindow(new DisassemblyWindow(debugger, name));
	debugger.AddWindow(new BreakpointsWindow(debugger, name));
	debugger.AddWindow(new WatchpointsWindow(debugger, name));
	debugger.AddWindow(new CallStackWindow(debugger, name));
	debugger.AddWindow(new TraceWindow(debugger, name));
	if (dynamic_cast<IM68000*>(&processor) != nullptr)
	{
		debugger.AddWindow(new ExceptionsWindow(debugger, name));
	}
	if (processor.ActiveDisassemblySupported())
	{
		debugger.AddWindow(new ActiveDisassemblyWindow(debugger, name));
	}
}
