# Builds Exodus for Linux, using SDL and Dear ImGui, and a test program without a user interface. This doesn't use the Win32 API, or
# the replacement for it which is part of the macOS port.
#     cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++ && cmake --build build-linux
cmake_minimum_required(VERSION 3.20)
project(ExodusLinux CXX)

option(EXODUS_BUILD_SDL "Build the application. Without this, only the test program is built, and SDL isn't needed." ON)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
	message(FATAL_ERROR "This build only supports Linux.")
endif()
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	message(FATAL_ERROR "Please use clang, by adding -DCMAKE_CXX_COMPILER=clang++. The source uses __declspec, which GCC doesn't support on Linux.")
endif()
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(EXPAT REQUIRED)
find_package(JPEG REQUIRED)
find_package(PNG REQUIRED)
find_package(TIFF REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

get_filename_component(EXODUS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

add_library(ExodusCommon INTERFACE)
target_include_directories(ExodusCommon INTERFACE "${EXODUS_DIR}/Support Libraries" "${EXODUS_DIR}/ExodusSDK" "${EXODUS_DIR}/Devices")
target_compile_definitions(ExodusCommon INTERFACE _STATICLIB EX_DLLINTERFACE EXODUS_NO_WIN32)
target_compile_options(ExodusCommon INTERFACE -fms-extensions -w)
target_link_libraries(ExodusCommon INTERFACE Threads::Threads)

function(exodus_library name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/${directory}/*.cpp")
	# These are only used by the existing user interface
	list(FILTER sources EXCLUDE REGEX "/(WindowFunctions|ViewBase|ViewPresenterBase)\\.cpp$")
	add_library(${name} STATIC ${sources})
	target_link_libraries(${name} PUBLIC ExodusCommon ${ARGN})
endfunction()

exodus_library(WindowsSupport "Support Libraries/WindowsSupport")
exodus_library(ThreadLib "Support Libraries/ThreadLib" WindowsSupport)
exodus_library(Stream "Support Libraries/Stream" WindowsSupport)
exodus_library(ZIP "Support Libraries/ZIP" Stream ZLIB::ZLIB)
exodus_library(Debug "Support Libraries/Debug" ZIP)
exodus_library(HierarchicalStorage "Support Libraries/HierarchicalStorage" Stream EXPAT::EXPAT)
exodus_library(Image "Support Libraries/Image" Debug Stream JPEG::JPEG PNG::PNG TIFF::TIFF)
exodus_library(AudioStream "Support Libraries/AudioStream" WindowsSupport)
exodus_library(DeviceInterface "ExodusSDK/DeviceInterface" WindowsSupport)
exodus_library(ExtensionInterface "ExodusSDK/ExtensionInterface" DeviceInterface)
exodus_library(SystemInterface "ExodusSDK/SystemInterface" ExtensionInterface)
exodus_library(Device "ExodusSDK/Device" DeviceInterface)
exodus_library(GenericAccess "ExodusSDK/GenericAccess" ThreadLib)
exodus_library(Processor "ExodusSDK/Processor" Device GenericAccess Stream ThreadLib)

# Plugins may contain unrelated types with the same name, so each one is a separate module which is loaded with RTLD_LOCAL.
function(exodus_plugin name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/${directory}/*.cpp")
	list(FILTER sources EXCLUDE REGEX "System/(OldDataRemapTable|VideoBuffer)\\.cpp$")
	add_library(${name} MODULE ${sources})
	target_link_libraries(${name} PRIVATE ${ARGN})
	target_link_options(${name} PRIVATE LINKER:--no-undefined)
	set_target_properties(${name} PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
	set_property(GLOBAL APPEND PROPERTY EXODUS_PLUGINS ${name})
endfunction()

exodus_plugin(System "System" SystemInterface ThreadLib HierarchicalStorage Image ZIP Debug Stream)
exodus_plugin(315-5313 "Devices/315-5313" Processor GenericAccess Device Image ThreadLib Debug Stream)
foreach(device M68000 MD1600IO Memory Z80)
	exodus_plugin(${device} "Devices/${device}" Processor GenericAccess Device ThreadLib Debug Stream)
endforeach()
foreach(device SN76489 YM2612)
	exodus_plugin(${device} "Devices/${device}" Processor GenericAccess Device ThreadLib Debug Stream AudioStream)
endforeach()

# Loads the plugins, the console and ROMs. Each program uses this.
file(GLOB commonSources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/Common/*.cpp")
add_library(EmulatorHost STATIC ${commonSources} "${EXODUS_DIR}/Exodus/DeviceInfo.cpp" "${EXODUS_DIR}/Exodus/SystemInfo.cpp")
target_link_libraries(EmulatorHost PUBLIC SystemInterface Processor HierarchicalStorage ThreadLib Stream ZIP ${CMAKE_DL_LIBS})
get_property(EXODUS_PLUGINS GLOBAL PROPERTY EXODUS_PLUGINS)
file(GLOB modules CONFIGURE_DEPENDS "${EXODUS_DIR}/Data/Modules/*.xml")
add_custom_target(Modules COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/Modules"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${modules} "${CMAKE_BINARY_DIR}/Modules")

function(exodus_program name)
	add_executable(${name} ${ARGN})
	target_link_libraries(${name} PRIVATE EmulatorHost)
	add_dependencies(${name} Modules ${EXODUS_PLUGINS})
endfunction()

exodus_program(exodus-headless Headless/Main.cpp)
exodus_program(exodus-host-test Tests/HostTest.cpp)
exodus_program(exodus-debugger-test Tests/DebuggerTest.cpp)
exodus_program(exodus-frame-test Tests/FrameTest.cpp)
enable_testing()
add_test(NAME host COMMAND exodus-host-test)
add_test(NAME debugger COMMAND exodus-debugger-test)
add_test(NAME frame COMMAND exodus-frame-test)

if(EXODUS_BUILD_SDL)
	find_package(SDL3 REQUIRED)
	include(FetchContent)
	# To use a copy which has already been downloaded, add -DFETCHCONTENT_SOURCE_DIR_IMGUI=path
	FetchContent_Declare(imgui URL "https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b-docking.tar.gz"
		URL_HASH SHA256=90ded916bd57db2e0e171b6b098940a47c6f5042725dcdc67fb19940ca8bfdcc)
	FetchContent_MakeAvailable(imgui)
	add_library(ImGui STATIC "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp" "${imgui_SOURCE_DIR}/imgui_tables.cpp" "${imgui_SOURCE_DIR}/imgui_widgets.cpp")
	target_include_directories(ImGui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")

	# The debugger windows don't use SDL, so that other programs can show them too
	file(GLOB debuggerSources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/Debugger/*.cpp")
	add_library(DebuggerWindows STATIC ${debuggerSources})
	target_link_libraries(DebuggerWindows PUBLIC EmulatorHost ImGui)

	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/SDL/*.cpp")
	exodus_program(exodus ${sources} "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp" "${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp")
	target_link_libraries(exodus PRIVATE DebuggerWindows SDL3::SDL3)
endif()
