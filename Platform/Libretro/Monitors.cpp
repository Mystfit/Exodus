#include "Monitors.h"
#include <dlfcn.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <string>

// The DPI which X11 programs treat as a scale of 1
static const float NormalDPI = 96.0f;

// The frontend waits while this talks to the Wayland compositor, so give up if it doesn't answer
static const std::chrono::milliseconds WaylandTimeout(250);

//----------------------------------------------------------------------------------------------------------------------
// Wayland
//----------------------------------------------------------------------------------------------------------------------
// Asks the compositor about its monitors, using a connection of its own. This only needs four kinds of request, so it writes the
// messages itself instead of depending on libwayland. The numbers are from wayland.xml and xdg-output-unstable-v1.xml. A message has the
// object it's for, then its size and type, and then its arguments. Everything is a multiple of 32 bits.
class WaylandMonitors
{
public:
	struct Output
	{
		int modeWidth = 0;
		int modeHeight = 0;
		bool rotated = false;
		int x = 0; // The rest uses the coordinates which programs without a scale see
		int y = 0;
		int width = 0;
		int height = 0;
	};

public:
	~WaylandMonitors();
	bool Find();
	const std::map<uint32_t, Output>& GetOutputs() const { return _outputs; }

private:
	// Objects. The first one always exists, and each of the others gets the next number when it's created.
	static constexpr uint32_t DisplayID = 1;
	static constexpr uint32_t RegistryID = 2;

	// Requests
	static constexpr uint16_t DisplaySync = 0;
	static constexpr uint16_t DisplayGetRegistry = 1;
	static constexpr uint16_t RegistryBind = 0;
	static constexpr uint16_t OutputManagerGetXDGOutput = 1;

	// Events
	static constexpr uint16_t DisplayError = 0;
	static constexpr uint16_t RegistryGlobal = 0;
	static constexpr uint16_t OutputGeometry = 0;
	static constexpr uint16_t OutputMode = 1;
	static constexpr uint16_t XDGOutputLogicalPosition = 0;
	static constexpr uint16_t XDGOutputLogicalSize = 1;

	static constexpr uint32_t OutputModeCurrent = 1;
	static constexpr uint32_t InterfaceVersion = 2;
	static constexpr size_t HeaderSize = 8;

private:
	bool Connect();
	bool Send(uint32_t object, uint16_t request, const std::vector<uint32_t>& arguments);
	uint32_t Bind(uint32_t name, const std::string& interface);
	bool WaitForReplies();
	void HandleEvent(uint32_t object, uint16_t event, const uint32_t* arguments, size_t count);
	static std::string GetString(const uint32_t* arguments, size_t count, size_t& position);
	static void AddString(std::vector<uint32_t>& arguments, const std::string& text);

private:
	int _socket = -1;
	bool _failed = false;
	std::chrono::steady_clock::time_point _endTime;
	uint32_t _nextID = RegistryID + 1;
	uint32_t _outputManager = 0;
	std::map<uint32_t, Output> _outputs;
	std::map<uint32_t, uint32_t> _outputsForXDGOutputs;
};

//----------------------------------------------------------------------------------------------------------------------
WaylandMonitors::~WaylandMonitors()
{
	if (_socket >= 0)
	{
		close(_socket);
	}
}

//----------------------------------------------------------------------------------------------------------------------
bool WaylandMonitors::Find()
{
	// The first replies describe what the compositor has, and the next ones describe each monitor
	_endTime = std::chrono::steady_clock::now() + WaylandTimeout;
	if (!Connect() || !Send(DisplayID, DisplayGetRegistry, {RegistryID}) || !WaitForReplies() || (_outputManager == 0))
	{
		return false;
	}
	for (const std::pair<const uint32_t, Output>& output : _outputs)
	{
		uint32_t id = _nextID++;
		_outputsForXDGOutputs[id] = output.first;
		if (!Send(_outputManager, OutputManagerGetXDGOutput, {id, output.first}))
		{
			return false;
		}
	}
	return WaitForReplies() && !_outputs.empty()
		&& std::all_of(_outputs.begin(), _outputs.end(), [](const std::pair<const uint32_t, Output>& output) { return (output.second.modeWidth > 0) && (output.second.modeHeight > 0) && (output.second.width > 0) && (output.second.height > 0); });
}

//----------------------------------------------------------------------------------------------------------------------
bool WaylandMonitors::Connect()
{
	const char* name = getenv("WAYLAND_DISPLAY");
	const char* directory = getenv("XDG_RUNTIME_DIR");
	if ((name == nullptr) || (name[0] == '\0') || ((name[0] != '/') && (directory == nullptr)))
	{
		return false;
	}
	std::string path = (name[0] == '/')? std::string(name): (std::string(directory) + "/" + name);
	sockaddr_un address = {};
	address.sun_family = AF_UNIX;
	if (path.size() >= sizeof(address.sun_path))
	{
		return false;
	}
	memcpy(address.sun_path, path.c_str(), path.size());
	_socket = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	return (_socket >= 0) && (connect(_socket, (const sockaddr*)&address, sizeof(address)) == 0);
}

//----------------------------------------------------------------------------------------------------------------------
bool WaylandMonitors::Send(uint32_t object, uint16_t request, const std::vector<uint32_t>& arguments)
{
	std::vector<uint32_t> message = {object, (uint32_t)((HeaderSize + (arguments.size() * sizeof(uint32_t))) << 16) | request};
	message.insert(message.end(), arguments.begin(), arguments.end());
	size_t size = message.size() * sizeof(uint32_t);
	return send(_socket, message.data(), size, MSG_NOSIGNAL) == (ssize_t)size;
}

//----------------------------------------------------------------------------------------------------------------------
uint32_t WaylandMonitors::Bind(uint32_t name, const std::string& interface)
{
	uint32_t id = _nextID++;
	std::vector<uint32_t> arguments = {name};
	AddString(arguments, interface);
	arguments.push_back(InterfaceVersion);
	arguments.push_back(id);
	_failed |= !Send(RegistryID, RegistryBind, arguments);
	return id;
}

//----------------------------------------------------------------------------------------------------------------------
// The compositor answers requests in order, so the reply to this one comes after all of the others
bool WaylandMonitors::WaitForReplies()
{
	uint32_t callback = _nextID++;
	if (!Send(DisplayID, DisplaySync, {callback}))
	{
		return false;
	}
	std::vector<unsigned char> received;
	bool finished = false;
	while (!finished && !_failed)
	{
		std::chrono::milliseconds timeLeft = std::chrono::duration_cast<std::chrono::milliseconds>(_endTime - std::chrono::steady_clock::now());
		pollfd waiting = {_socket, POLLIN, 0};
		unsigned char buffer[4096];
		ssize_t size = ((timeLeft.count() > 0) && (poll(&waiting, 1, (int)timeLeft.count()) > 0))? recv(_socket, buffer, sizeof(buffer), 0): 0;
		if (size <= 0)
		{
			return false;
		}
		received.insert(received.end(), buffer, buffer + size);
		size_t position = 0;
		while ((received.size() - position) >= HeaderSize)
		{
			uint32_t header[HeaderSize / sizeof(uint32_t)];
			memcpy(header, &received[position], HeaderSize);
			size_t messageSize = header[1] >> 16;
			if ((messageSize < HeaderSize) || ((messageSize % sizeof(uint32_t)) != 0))
			{
				return false;
			}
			if ((received.size() - position) < messageSize)
			{
				break;
			}
			std::vector<uint32_t> arguments((messageSize - HeaderSize) / sizeof(uint32_t));
			if (!arguments.empty())
			{
				memcpy(arguments.data(), &received[position + HeaderSize], messageSize - HeaderSize);
			}
			finished |= (header[0] == callback);
			HandleEvent(header[0], (uint16_t)header[1], arguments.data(), arguments.size());
			position += messageSize;
		}
		received.erase(received.begin(), received.begin() + (ptrdiff_t)position);
	}
	return !_failed;
}

//----------------------------------------------------------------------------------------------------------------------
void WaylandMonitors::HandleEvent(uint32_t object, uint16_t event, const uint32_t* arguments, size_t count)
{
	if ((object == DisplayID) && (event == DisplayError))
	{
		_failed = true;
	}
	else if ((object == RegistryID) && (event == RegistryGlobal) && (count > 1))
	{
		// The arguments are the name, the interface and its version
		size_t position = 1;
		std::string interface = GetString(arguments, count, position);
		if ((position >= count) || (arguments[position] < InterfaceVersion))
		{
			return;
		}
		if (interface == "wl_output")
		{
			_outputs[Bind(arguments[0], interface)] = Output();
		}
		else if (interface == "zxdg_output_manager_v1")
		{
			_outputManager = Bind(arguments[0], interface);
		}
	}
	else if (_outputs.count(object) != 0)
	{
		Output& output = _outputs[object];
		if ((event == OutputGeometry) && (count > 0))
		{
			// The last argument is the rotation in quarter turns, and whether it's also mirrored
			output.rotated = ((arguments[count - 1] & 1) != 0);
		}
		else if ((event == OutputMode) && (count >= 3) && ((arguments[0] & OutputModeCurrent) != 0))
		{
			output.modeWidth = (int)arguments[1];
			output.modeHeight = (int)arguments[2];
		}
	}
	else if ((_outputsForXDGOutputs.count(object) != 0) && (count >= 2))
	{
		Output& output = _outputs[_outputsForXDGOutputs[object]];
		if (event == XDGOutputLogicalPosition)
		{
			output.x = (int)arguments[0];
			output.y = (int)arguments[1];
		}
		else if (event == XDGOutputLogicalSize)
		{
			output.width = (int)arguments[0];
			output.height = (int)arguments[1];
		}
	}
}

//----------------------------------------------------------------------------------------------------------------------
// The size of a string includes the zero at the end, but not the bytes which fill up the last 32 bits
std::string WaylandMonitors::GetString(const uint32_t* arguments, size_t count, size_t& position)
{
	size_t size = arguments[position++];
	size_t argumentCount = (size + sizeof(uint32_t) - 1) / sizeof(uint32_t);
	if ((size == 0) || (argumentCount > (count - position)))
	{
		position = count;
		return "";
	}
	std::string text((const char*)&arguments[position], size - 1);
	position += argumentCount;
	return text;
}

//----------------------------------------------------------------------------------------------------------------------
void WaylandMonitors::AddString(std::vector<uint32_t>& arguments, const std::string& text)
{
	size_t size = text.size() + 1;
	size_t position = arguments.size() + 1;
	arguments.push_back((uint32_t)size);
	arguments.resize(position + ((size + sizeof(uint32_t) - 1) / sizeof(uint32_t)));
	memcpy(&arguments[position], text.c_str(), size);
}

//----------------------------------------------------------------------------------------------------------------------
// X11
//----------------------------------------------------------------------------------------------------------------------
// From Xrandr.h
struct X11Monitor
{
	unsigned long name;
	int primary;
	int automatic;
	int outputCount;
	int x;
	int y;
	int width;
	int height;
	int widthInMillimetres;
	int heightInMillimetres;
	unsigned long* outputs;
};

//----------------------------------------------------------------------------------------------------------------------
template<class T> static bool GetLibraryFunction(void* library, const char* name, T& function)
{
	function = (library != nullptr)? (T)dlsym(library, name): nullptr;
	return (function != nullptr);
}

//----------------------------------------------------------------------------------------------------------------------
// These libraries stay loaded, as the frontend uses them as well
static std::vector<FrontendWindow::Monitor> FindX11Monitors(void* display)
{
	std::vector<FrontendWindow::Monitor> monitors;
	void* library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
	int (*getDefaultScreen)(void*);
	int (*getSize[2])(void*, int);
	char* (*getDefault)(void*, const char*, const char*);
	unsigned long (*getRootWindow)(void*, int);
	if (!GetLibraryFunction(library, "XDefaultScreen", getDefaultScreen) || !GetLibraryFunction(library, "XDisplayWidth", getSize[0]) || !GetLibraryFunction(library, "XDisplayHeight", getSize[1])
		|| !GetLibraryFunction(library, "XGetDefault", getDefault) || !GetLibraryFunction(library, "XRootWindow", getRootWindow))
	{
		return monitors;
	}
	int screen = getDefaultScreen(display);

	// Desktops put their scale here, for programs which don't get it in another way
	const char* dpi = getDefault(display, "Xft", "dpi");
	float scale = (dpi != nullptr)? (strtof(dpi, nullptr) / NormalDPI): 0.0f;
	if (!(scale > 0))
	{
		scale = 1.0f;
	}

	void* monitorLibrary = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
	X11Monitor* (*getMonitors)(void*, unsigned long, int, int*);
	void (*freeMonitors)(X11Monitor*);
	if (GetLibraryFunction(monitorLibrary, "XRRGetMonitors", getMonitors) && GetLibraryFunction(monitorLibrary, "XRRFreeMonitors", freeMonitors))
	{
		int count = 0;
		X11Monitor* found = getMonitors(display, getRootWindow(display, screen), 1, &count);
		for (int i = 0; (found != nullptr) && (i < count); ++i)
		{
			monitors.push_back({found[i].width, found[i].height, scale});
		}
		if (found != nullptr)
		{
			freeMonitors(found);
		}
	}
	if (monitors.empty())
	{
		monitors.push_back({getSize[0](display, screen), getSize[1](display, screen), scale});
	}

	// With Wayland, X11 programs either have their own scale, or the compositor makes them larger. The whole screen only has the same size as
	// in Wayland's coordinates in the second case.
	WaylandMonitors wayland;
	if (wayland.Find())
	{
		int waylandWidth = 0;
		for (const std::pair<const uint32_t, WaylandMonitors::Output>& output : wayland.GetOutputs())
		{
			waylandWidth = std::max(waylandWidth, output.second.x + output.second.width);
		}
		scale = (waylandWidth > 0)? ((float)getSize[0](display, screen) / (float)waylandWidth): scale;
		for (FrontendWindow::Monitor& monitor : monitors)
		{
			monitor.scale = scale;
		}
	}
	return monitors;
}

//----------------------------------------------------------------------------------------------------------------------
// All systems
//----------------------------------------------------------------------------------------------------------------------
std::vector<FrontendWindow::Monitor> FindMonitors(void* x11Display)
{
	if (x11Display != nullptr)
	{
		return FindX11Monitors(x11Display);
	}
	std::vector<FrontendWindow::Monitor> monitors;
	WaylandMonitors wayland;
	if (wayland.Find())
	{
		for (const std::pair<const uint32_t, WaylandMonitors::Output>& item : wayland.GetOutputs())
		{
			const WaylandMonitors::Output& output = item.second;
			FrontendWindow::Monitor monitor;
			monitor.width = output.rotated? output.modeHeight: output.modeWidth;
			monitor.height = output.rotated? output.modeWidth: output.modeHeight;
			monitor.scale = (float)monitor.width / (float)output.width;
			monitors.push_back(monitor);
		}
	}
	return monitors;
}
