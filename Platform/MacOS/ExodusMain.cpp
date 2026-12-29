// Entry point for the macOS application.
//
// Exodus expects to be run from a writable folder which contains its settings, along with the "Data" and "Assemblies"
// folders. An application bundle can't be modified, so a folder is created for this in the user's library, using the
// default content from the application bundle. The EXODUS_HOME environment variable can be used to select another folder.
#include <windows.h>
#include <mach-o/dyld.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previousInstance, LPSTR commandLine, int showCommand);

static fs::path GetBundleContentsPath()
{
	uint32_t pathSize = 0;
	_NSGetExecutablePath(nullptr, &pathSize);
	std::vector<char> path(pathSize + 1);
	_NSGetExecutablePath(path.data(), &pathSize);
	return fs::canonical(path.data()).parent_path().parent_path();
}

static fs::path GetHomePath()
{
	const char* homeOverride = getenv("EXODUS_HOME");
	if ((homeOverride != nullptr) && (homeOverride[0] != '\0')) return fs::absolute(homeOverride);
	const char* userHome = getenv("HOME");
	return fs::path((userHome != nullptr)? userHome: "/tmp") / "Library" / "Application Support" / "Exodus";
}

static void PrepareHomeFolder(const fs::path& homePath, const fs::path& contentsPath)
{
	// Add any missing default files, without changing files which already exist.
	fs::create_directories(homePath);
	fs::path defaultsPath = contentsPath / "Resources" / "Defaults";
	if (fs::exists(defaultsPath)) fs::copy(defaultsPath, homePath, fs::copy_options::recursive | fs::copy_options::skip_existing);

	// Link to the plugins in the application bundle. This is updated each time, as the application may have been moved. If
	// a real folder is present, it's used as it is, so that other plugins can be used.
	fs::path assembliesPath = homePath / "Assemblies";
	if (fs::is_symlink(assembliesPath)) fs::remove(assembliesPath);
	if (!fs::exists(assembliesPath)) fs::create_directory_symlink(contentsPath / "PlugIns", assembliesPath);
}

int main(int argc, char* argv[])
{
	// The wide character output functions need a locale to be set in order to convert text. Only the character type is
	// changed, as the format of numbers must not depend on the user's region.
	setlocale(LC_CTYPE, "en_US.UTF-8");

	try
	{
		fs::path homePath = GetHomePath();
		PrepareHomeFolder(homePath, GetBundleContentsPath());
		fs::current_path(homePath);
	}
	catch (const std::exception& error)
	{
		fprintf(stderr, "Failed to prepare the Exodus data folder: %s\n", error.what());
		MessageBox(nullptr, L"Failed to prepare the Exodus data folder. Check that \"~/Library/Application Support/Exodus\" can be written to.", L"Exodus", MB_OK | MB_ICONERROR);
		return 1;
	}

	int result = WinMain(GetModuleHandle(nullptr), nullptr, (LPSTR)"", SW_SHOWDEFAULT);
	fflush(nullptr);

	// Worker threads may still be running at this point. Windows ends all other threads before static objects are
	// destroyed, so to get the same behaviour here we need to exit without destroying them.
	_exit(result);
}
