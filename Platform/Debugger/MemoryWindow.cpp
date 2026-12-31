// Shows and edits the contents of memory, either from one device, or everything a processor can see
#include "Debugger.h"
#include "DebuggerWidgets.h"
#include <algorithm>
#include <fstream>
#include <stdlib.h>

// How long a byte is highlighted for after it changes, in seconds
static const double ChangedDuration = 0.7;

//----------------------------------------------------------------------------------------------------------------------
class MemoryWindow :public AddressWindow
{
public:
	MemoryWindow(Debugger& debugger, const std::string& deviceName, const std::string& title, bool isProcessor)
	:AddressWindow(debugger, "Memory", title, 86, 24), _deviceName(deviceName), _isProcessor(isProcessor)
	{ }
	virtual bool UsesKeyboard() const { return true; }

	virtual void ShowAddress(unsigned int address)
	{
		_selectionStart = _selectionEnd = address;
		_editingLowerDigit = false;
		_scrollRequested = true;
	}

protected:
	virtual void Draw()
	{
		if (!FindMemory())
		{
			ImGui::TextDisabled("Not available");
			return;
		}
		unsigned int digits = (unsigned int)ToHex(_size - 1, 1).size();

		// Settings
		unsigned int address;
		if (EnterAddress("##Address", digits, address))
		{
			ShowAddress(std::min(address, _size - 1));
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(9));
		ImGui::Combo("##Group", &_groupSize, "Bytes\0Words\0Longs\0");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(GetEditWidth(9));
		ImGui::Combo("per row", &_rowSizeIndex, "8\0" "16\0" "32\0" "64\0");
		ImGui::SameLine();
		unsigned int start = std::min(_selectionStart, _selectionEnd);
		unsigned int end = std::max(_selectionStart, _selectionEnd);
		if (end > start)
		{
			ImGui::Text("%s-%s (%u bytes)", ToHex(start, digits).c_str(), ToHex(end, digits).c_str(), end - start + 1);
		}
		else
		{
			ImGui::Text("%s", ToHex(start, digits).c_str());
		}

		if (!_message.empty())
		{
			ImGui::SameLine();
			ImGui::TextDisabled("%s", _message.c_str());
		}

		if (ImGui::BeginChild("Bytes", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav))
		{
			DrawRows(digits);
			HandleKeys();
			DrawMenu();
		}
		ImGui::EndChild();
	}

private:
	unsigned char ReadByte(unsigned int address) const
	{
		if (_processor != nullptr)
		{
			return (unsigned char)_processor->GetMemorySpaceByte(address);
		}

		// The first byte of an entry is the highest one
		unsigned int entrySize = _memory->GetMemoryEntrySizeInBytes();
		unsigned int entry = _memory->ReadMemoryEntry(address / entrySize);
		return (unsigned char)(entry >> ((entrySize - 1 - (address % entrySize)) * 8));
	}

	void WriteByte(unsigned int address, unsigned int value)
	{
		if (_processor != nullptr)
		{
			_processor->SetMemorySpaceByte(address, value);
			return;
		}
		unsigned int entrySize = _memory->GetMemoryEntrySizeInBytes();
		unsigned int shift = (entrySize - 1 - (address % entrySize)) * 8;
		unsigned int entry = _memory->ReadMemoryEntry(address / entrySize);
		_memory->WriteMemoryEntry(address / entrySize, (entry & ~(0xFFu << shift)) | (value << shift));
	}

	// Reads the rows which can be seen, and remembers when each byte last changed
	void ReadVisibleBytes(unsigned int start, unsigned int count)
	{
		double time = ImGui::GetTime();
		std::vector<Byte> bytes(count);
		for (unsigned int i = 0; i < count; ++i)
		{
			unsigned int address = start + i;
			Byte& byte = bytes[i];
			byte.value = ReadByte(address);
			if ((address >= _visibleStart) && ((address - _visibleStart) < _visibleBytes.size()))
			{
				const Byte& previous = _visibleBytes[address - _visibleStart];
				byte.changeTime = (previous.value != byte.value)? time: previous.changeTime;
			}
		}
		_visibleStart = start;
		_visibleBytes = std::move(bytes);
	}

	void DrawRows(unsigned int digits)
	{
		unsigned int rowSize = 8u << _rowSizeIndex;
		unsigned int groupSize = 1u << _groupSize;
		int rowCount = (int)((_size + rowSize - 1) / rowSize);
		float characterWidth = GetTextWidth(1);
		float rowHeight = ImGui::GetTextLineHeightWithSpacing();
		float bytesStart = characterWidth * (float)(digits + 2);
		float textStart = bytesStart + (characterWidth * ((float)(rowSize * 2) + (float)(rowSize / groupSize) + 1));
		auto getByteStart = [&](unsigned int column) { return bytesStart + (characterWidth * (float)((column * 2) + (column / groupSize))); };
		ImVec2 mouse = ImGui::GetMousePos();
		bool hovered = ImGui::IsWindowHovered();
		if (_scrollRequested)
		{
			ImGui::SetScrollY(std::max((((float)(_selectionStart / rowSize) + 0.5f) * rowHeight) - (ImGui::GetWindowHeight() * 0.4f), 0.0f));
			_scrollRequested = false;
		}
		bool readBytes = false;
		unsigned int selectionStart = std::min(_selectionStart, _selectionEnd);
		unsigned int selectionEnd = std::max(_selectionStart, _selectionEnd);
		double time = ImGui::GetTime();
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		ImGuiListClipper clipper;
		clipper.Begin(rowCount, rowHeight);
		while (clipper.Step())
		{
			if (!readBytes && (clipper.DisplayEnd > clipper.DisplayStart))
			{
				unsigned int start = (unsigned int)clipper.DisplayStart * rowSize;
				ReadVisibleBytes(start, std::min((unsigned int)clipper.DisplayEnd * rowSize, _size) - start);
				readBytes = true;
			}
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			{
				unsigned int rowAddress = (unsigned int)row * rowSize;
				ImVec2 position = ImGui::GetCursorScreenPos();
				drawList->AddText(position, ImGui::GetColorU32(ImGuiCol_TextDisabled), ToHex(rowAddress, digits).c_str());
				for (unsigned int column = 0; (column < rowSize) && ((rowAddress + column) < _size); ++column)
				{
					unsigned int address = rowAddress + column;
					if ((address < _visibleStart) || ((address - _visibleStart) >= _visibleBytes.size()))
					{
						continue;
					}
					const Byte& byte = _visibleBytes[address - _visibleStart];
					float x = position.x + getByteStart(column);
					float textX = position.x + textStart + (characterWidth * (float)column);
					bool selected = (address >= selectionStart) && (address <= selectionEnd);
					if (selected)
					{
						bool joined = (address != selectionEnd) && ((column + 1) < rowSize);
						float right = joined? (position.x + getByteStart(column + 1)): (x + (characterWidth * 2));
						drawList->AddRectFilled(ImVec2(x, position.y), ImVec2(right, position.y + rowHeight), SelectedRowColor);
						drawList->AddRectFilled(ImVec2(textX, position.y), ImVec2(textX + characterWidth, position.y + rowHeight), SelectedRowColor);
						if (_editingLowerDigit && (address == selectionStart))
						{
							drawList->AddRect(ImVec2(x + characterWidth, position.y), ImVec2(x + (characterWidth * 2), position.y + rowHeight), IM_COL32_WHITE);
						}
					}

					// Bytes which have just changed are shown for a moment
					ImU32 color = ImGui::GetColorU32((byte.value == 0)? ImGuiCol_TextDisabled: ImGuiCol_Text);
					if ((byte.changeTime != 0) && ((time - byte.changeTime) < ChangedDuration))
					{
						color = ChangedColor;
					}
					if ((_memory != nullptr) && _memory->IsMemoryLockingSupported() && _memory->IsAddressLocked(address / _memory->GetMemoryEntrySizeInBytes()))
					{
						color = LockedColor;
					}
					static const char hexDigits[] = "0123456789ABCDEF";
					char text[3] = {hexDigits[byte.value >> 4], hexDigits[byte.value & 0x0F], '\0'};
					drawList->AddText(ImVec2(x, position.y), color, text);
					char character[2] = {((byte.value >= 0x20) && (byte.value < 0x7F))? (char)byte.value: '.', '\0'};
					drawList->AddText(ImVec2(textX, position.y), color, character);

					// Select with the mouse
					bool overByte = ((mouse.x >= x) && (mouse.x < (position.x + getByteStart(column + 1)))) || ((mouse.x >= textX) && (mouse.x < (textX + characterWidth)));
					if (hovered && overByte && (mouse.y >= position.y) && (mouse.y < (position.y + rowHeight)))
					{
						if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !selected))
						{
							_selectionEnd = address;
							_selectionStart = ImGui::GetIO().KeyShift? _selectionStart: address;
							_editingLowerDigit = false;
							_selecting = true;
						}
						else if (_selecting && ImGui::IsMouseDown(ImGuiMouseButton_Left))
						{
							_selectionEnd = address;
						}
					}
				}
				ImGui::Dummy(ImVec2(textStart + (characterWidth * (float)rowSize), ImGui::GetTextLineHeight()));
			}
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			_selecting = false;
		}
	}

	void MoveSelection(int distance)
	{
		long long address = (long long)_selectionEnd + distance;
		if ((address >= 0) && (address < (long long)_size))
		{
			_selectionEnd = (unsigned int)address;
		}
		if (!ImGui::GetIO().KeyShift)
		{
			_selectionStart = _selectionEnd;
		}
		_editingLowerDigit = false;

		// Keep it where it can be seen
		unsigned int rowSize = 8u << _rowSizeIndex;
		float rowHeight = ImGui::GetTextLineHeightWithSpacing();
		float y = (float)(_selectionEnd / rowSize) * rowHeight;
		if (y < ImGui::GetScrollY())
		{
			ImGui::SetScrollY(y);
		}
		else if ((y + (rowHeight * 2)) > (ImGui::GetScrollY() + ImGui::GetWindowHeight()))
		{
			ImGui::SetScrollY(y + (rowHeight * 2) - ImGui::GetWindowHeight());
		}
	}

	void HandleKeys()
	{
		ImGuiIO& io = ImGui::GetIO();
		if (!ImGui::IsWindowFocused() || ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("Menu"))
		{
			return;
		}
		int rowSize = 8 << _rowSizeIndex;
		int pageSize = rowSize * std::max((int)(ImGui::GetWindowHeight() / ImGui::GetTextLineHeightWithSpacing()) - 1, 1);
		if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) MoveSelection(-1);
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) MoveSelection(1);
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) MoveSelection(-rowSize);
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) MoveSelection(rowSize);
		if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) MoveSelection(-pageSize);
		if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) MoveSelection(pageSize);
		if (io.KeyCtrl)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_C))
			{
				Copy();
			}
			if (ImGui::IsKeyPressed(ImGuiKey_V))
			{
				Paste();
			}
			return;
		}

		// Typing replaces one digit at a time
		for (ImWchar character : io.InputQueueCharacters)
		{
			unsigned int digit;
			if ((character >= '0') && (character <= '9')) digit = character - (unsigned int)'0';
			else if ((character >= 'a') && (character <= 'f')) digit = character - (unsigned int)'a' + 10;
			else if ((character >= 'A') && (character <= 'F')) digit = character - (unsigned int)'A' + 10;
			else continue;
			unsigned int address = std::min(_selectionStart, _selectionEnd);
			unsigned int value = ReadByte(address);
			WriteByte(address, _editingLowerDigit? ((value & 0xF0) | digit): ((value & 0x0F) | (digit << 4)));
			_selectionStart = _selectionEnd = address;
			_editingLowerDigit = !_editingLowerDigit;
			if (!_editingLowerDigit)
			{
				bool shift = io.KeyShift;
				io.KeyShift = false;
				MoveSelection(1);
				io.KeyShift = shift;
			}
		}
		io.InputQueueCharacters.resize(0);
	}

	void Copy() const
	{
		std::string text;
		unsigned int end = std::max(_selectionStart, _selectionEnd);
		for (unsigned int address = std::min(_selectionStart, _selectionEnd); address <= end; ++address)
		{
			text += (text.empty()? "": " ") + ToHex(ReadByte(address), 2);
		}
		ImGui::SetClipboardText(text.c_str());
	}

	void Paste()
	{
		const char* text = ImGui::GetClipboardText();
		unsigned int address = std::min(_selectionStart, _selectionEnd);
		std::string digits;
		for (; (text != nullptr) && (*text != '\0') && (address < _size); ++text)
		{
			if (!isxdigit((unsigned char)*text))
			{
				continue;
			}
			digits += *text;
			if (digits.size() == 2)
			{
				WriteByte(address++, (unsigned int)strtoul(digits.c_str(), nullptr, 16));
				digits.clear();
			}
		}
	}

	// The memory may have gone by the time a file has been chosen
	bool FindMemory()
	{
		_memory = _isProcessor? nullptr: dynamic_cast<IMemory*>(_debugger.GetDevice(_deviceName));
		_processor = _isProcessor? _debugger.GetProcessor(_deviceName): nullptr;
		_size = 0;
		if (_processor != nullptr)
		{
			_size = _processor->GetAddressBusMask() + 1;
		}
		else if (_memory != nullptr)
		{
			_size = _memory->GetMemoryEntryCount() * _memory->GetMemoryEntrySizeInBytes();
		}
		return (_size > 0);
	}

	void SaveToFile(unsigned int start, unsigned int end)
	{
		_debugger.ChooseFile(true, {{"Binary files", "bin"}}, "", [this, start, end](const std::string& chosenPath)
		{
			std::string path = Debugger::AddExtension(chosenPath, ".bin");
			std::vector<char> data;
			if (FindMemory())
			{
				for (unsigned int address = start; (address <= end) && (address < _size); ++address)
				{
					data.push_back((char)ReadByte(address));
				}
			}
			std::ofstream file(path, std::ios::binary);
			file.write(data.data(), (std::streamsize)data.size());
			file.close();
			_message = (file.good()? "Saved ": "Could not save ") + path;
		});
	}

	void LoadFromFile(unsigned int start)
	{
		_debugger.ChooseFile(false, {{"All files", "*"}}, "", [this, start](const std::string& path)
		{
			std::ifstream file(path, std::ios::binary);
			std::vector<char> data;
			char character;
			size_t space = (FindMemory() && (start < _size))? (_size - start): 0;
			while ((data.size() < space) && file.get(character))
			{
				data.push_back(character);
			}
			for (size_t i = 0; i < data.size(); ++i)
			{
				WriteByte(start + (unsigned int)i, (unsigned char)data[i]);
			}
			_message = data.empty()? ("Could not read " + path): ("Loaded " + std::to_string(data.size()) + " bytes");
		});
	}

	void DrawMenu()
	{
		if (!ImGui::BeginPopupContextWindow("Menu"))
		{
			return;
		}
		unsigned int start = std::min(_selectionStart, _selectionEnd);
		unsigned int end = std::max(_selectionStart, _selectionEnd);
		if (ImGui::MenuItem("Copy", "Ctrl+C"))
		{
			Copy();
		}
		if (ImGui::MenuItem("Paste", "Ctrl+V"))
		{
			Paste();
		}
		ImGui::SetNextItemWidth(GetEditWidth(4));
		if (ImGui::InputScalar("Fill with", ImGuiDataType_U8, &_fillValue, nullptr, nullptr, "%02X", ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal))
		{
			for (unsigned int address = start; address <= end; ++address)
			{
				WriteByte(address, _fillValue);
			}
			ImGui::CloseCurrentPopup();
		}
		if ((_memory != nullptr) && _memory->IsMemoryLockingSupported())
		{
			unsigned int entrySize = _memory->GetMemoryEntrySizeInBytes();
			unsigned int firstEntry = start / entrySize;
			bool locked = _memory->IsAddressLocked(firstEntry);
			if (ImGui::MenuItem("Lock", nullptr, locked))
			{
				_memory->LockMemoryBlock(firstEntry, (end / entrySize) - firstEntry + 1, !locked);
			}
		}
		ImGui::Separator();
		if (ImGui::MenuItem("Save Selection to File...", nullptr, false, end > start))
		{
			SaveToFile(start, end);
		}
		if (ImGui::MenuItem("Save Everything to File..."))
		{
			SaveToFile(0, _size - 1);
		}
		if (ImGui::MenuItem(("Load File at " + ToHex(start, 1) + "...").c_str()))
		{
			LoadFromFile(start);
		}
		if ((_processor != nullptr) && ImGui::MenuItem("Show Code"))
		{
			_debugger.ShowDisassembly(_deviceName, start);
		}
		ImGui::EndPopup();
	}

private:
	struct Byte
	{
		unsigned char value = 0;
		double changeTime = 0;
	};

private:
	std::string _deviceName;
	bool _isProcessor;
	IMemory* _memory = nullptr;
	IProcessor* _processor = nullptr;
	unsigned int _size = 0;
	int _groupSize = 1;
	int _rowSizeIndex = 1;
	unsigned int _selectionStart = 0;
	unsigned int _selectionEnd = 0;
	bool _selecting = false;
	bool _editingLowerDigit = false;
	bool _scrollRequested = false;
	unsigned int _visibleStart = 0;
	std::vector<Byte> _visibleBytes;
	unsigned char _fillValue = 0;
	std::string _message;
};

//----------------------------------------------------------------------------------------------------------------------
void AddMemoryWindow(Debugger& debugger, const std::string& deviceName)
{
	debugger.AddWindow(new MemoryWindow(debugger, deviceName, deviceName, false));
}

//----------------------------------------------------------------------------------------------------------------------
void AddProcessorMemoryWindow(Debugger& debugger, const std::string& processorName)
{
	debugger.AddWindow(new MemoryWindow(debugger, processorName, "Everything the " + processorName + " can see", true));
}
