#include "FileWindow.h"
#include "../Debugger/Debugger.h"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <stdio.h>

static const char* const WindowID = "###FileWindow";

//----------------------------------------------------------------------------------------------------------------------
FileWindow::FileWindow(const std::string& directory)
:_directory(directory)
{ }

//----------------------------------------------------------------------------------------------------------------------
void FileWindow::Open(bool save, const std::vector<IDebuggerPlatform::FileFilter>& filters, const std::string& currentPath, const IDebuggerPlatform::FileCallback& chosen)
{
	_save = save;
	_chosen = chosen;
	_extensions.clear();
	for (const IDebuggerPlatform::FileFilter& filter : filters)
	{
		std::istringstream extensions(filter.pattern);
		std::string extension;
		while (std::getline(extensions, extension, ';'))
		{
			_extensions.push_back("." + extension);
		}
	}

	// Only show the name of files which are in the folder
	std::filesystem::path path(currentPath);
	snprintf(_name, sizeof(_name), "%s", ((path.parent_path() == _directory)? path.filename(): path).c_str());
	FindFiles();
	_openRequested = true;
}

//----------------------------------------------------------------------------------------------------------------------
void FileWindow::FindFiles()
{
	_names.clear();
	bool showAll = (std::find(_extensions.begin(), _extensions.end(), ".*") != _extensions.end());
	std::error_code error;
	for (std::filesystem::directory_iterator i(_directory, error), end; !error && (i != end); i.increment(error))
	{
		std::error_code typeError;
		std::string extension = i->path().extension();
		if (i->is_regular_file(typeError) && (showAll || (std::find(_extensions.begin(), _extensions.end(), extension) != _extensions.end())))
		{
			_names.push_back(i->path().filename());
		}
	}
	std::sort(_names.begin(), _names.end());
}

//----------------------------------------------------------------------------------------------------------------------
std::string FileWindow::GetPath() const
{
	std::string name = _name;
	if (name.empty())
	{
		return name;
	}
	if (_save && !_extensions.empty() && (_extensions.front() != ".*"))
	{
		name = Debugger::AddExtension(name, _extensions.front().c_str());
	}

	// If the name is a full path, this ignores the folder. Without a folder, it has to be one.
	std::filesystem::path path = std::filesystem::path(_directory) / name;
	return path.is_absolute()? path.string(): "";
}

//----------------------------------------------------------------------------------------------------------------------
void FileWindow::Draw()
{
	std::string title = std::string(_save? "Save File": "Open File") + WindowID;
	if (_openRequested)
	{
		ImGui::OpenPopup(title.c_str());
		_openRequested = false;
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		return;
	}

	// The list
	bool accepted = false;
	float width = ImGui::GetFontSize() * 36;
	ImGui::TextDisabled("%s", _directory.c_str());
	if (ImGui::BeginListBox("##Files", ImVec2(width, ImGui::GetTextLineHeightWithSpacing() * 12)))
	{
		for (const std::string& name : _names)
		{
			if (ImGui::Selectable(name.c_str(), name == _name, ImGuiSelectableFlags_AllowDoubleClick))
			{
				snprintf(_name, sizeof(_name), "%s", name.c_str());

				// Use the button to replace a file
				accepted = !_save && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
			}
		}
		if (_names.empty())
		{
			ImGui::TextDisabled("There are no files of this type here");
		}
		ImGui::EndListBox();
	}
	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::SetNextItemWidth(width);
	accepted |= ImGui::InputTextWithHint("##Name", "Name, or the full path", _name, sizeof(_name), ImGuiInputTextFlags_EnterReturnsTrue);

	// The buttons
	std::string path = GetPath();
	std::error_code error;
	bool exists = !path.empty() && std::filesystem::is_regular_file(path, error);
	bool available = !path.empty() && (_save || exists) && !std::filesystem::is_directory(path, error);
	ImGui::BeginDisabled(!available);
	accepted |= ImGui::Button(!_save? "Open": (exists? "Replace": "Save"));
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
	{
		ImGui::CloseCurrentPopup();
	}
	else if (accepted && available)
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		if (_save)
		{
			std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
		}

		// This could open the window again
		IDebuggerPlatform::FileCallback chosen = _chosen;
		chosen(path);
		return;
	}
	ImGui::EndPopup();
}
