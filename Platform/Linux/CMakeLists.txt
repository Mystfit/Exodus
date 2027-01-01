# Builds Exodus for Linux, using SDL and Dear ImGui, a libretro core, and a test program without a user interface. This doesn't use the Win32 API, or
# the replacement for it which is part of the macOS port.
#     cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++ && cmake --build build-linux
cmake_minimum_required(VERSION 3.20)
project(ExodusLinux CXX)

option(EXODUS_BUILD_SDL "Build the application. Without this, SDL isn't needed." ON)
option(EXODUS_BUILD_LIBRETRO "Build the libretro core. This compiles the plugins again." ON)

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

# Devices, the system and their libraries call small functions in each other very often. This lets the compiler combine them, which makes
# games 5 to 10% faster. Debug builds don't use it.
include(CheckIPOSupported)
check_ipo_supported(RESULT EXODUS_LINK_TIME_OPTIMIZATION OUTPUT reason LANGUAGES CXX)
if(EXODUS_LINK_TIME_OPTIMIZATION)
	set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
else()
	message(STATUS "This compiler and linker can't use link-time optimization, so Exodus will be slower: ${reason}")
endif()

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

	# The libretro core has every plugin in one library, so give the names which they share a different prefix in each one. The functions
	# are declared in BuiltInPlugins.cpp. The rest are the classes which the processors both have.
	if(EXODUS_BUILD_LIBRETRO)
		string(REPLACE "-" "_" prefix "Plugin_${name}")
		add_library(${name}-builtin OBJECT ${sources})
		target_link_libraries(${name}-builtin PRIVATE ${ARGN})
		foreach(shared GetDeviceEntry GetSystemEntry GetInterfaceVersion)
			target_compile_definitions(${name}-builtin PRIVATE ${shared}=${prefix}_${shared})
		endforeach()
		if(name MATCHES "^(M68000|Z80)$")
			foreach(shared NOP NEG ExecuteTime EffectiveAddress)
				target_compile_definitions(${name}-builtin PRIVATE ${shared}=${prefix}_${shared})
			endforeach()
		endif()
	endif()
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
add_test(NAME debugger-frames COMMAND exodus-debugger-test --frames)
add_test(NAME frame COMMAND exodus-frame-test)

if(EXODUS_BUILD_SDL OR EXODUS_BUILD_LIBRETRO)
	include(FetchContent)
	# To use a copy which has already been downloaded, add -DFETCHCONTENT_SOURCE_DIR_IMGUI=path
	FetchContent_Declare(imgui URL "https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b-docking.tar.gz"
		URL_HASH SHA256=90ded916bd57db2e0e171b6b098940a47c6f5042725dcdc67fb19940ca8bfdcc)
	FetchContent_MakeAvailable(imgui)
	add_library(ImGui STATIC "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp" "${imgui_SOURCE_DIR}/imgui_tables.cpp" "${imgui_SOURCE_DIR}/imgui_widgets.cpp")
	target_include_directories(ImGui SYSTEM PUBLIC "${imgui_SOURCE_DIR}")

	# The debugger windows don't use SDL, so that the libretro core can show them too
	file(GLOB debuggerSources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/Debugger/*.cpp")
	add_library(DebuggerWindows STATIC ${debuggerSources})
	target_link_libraries(DebuggerWindows PUBLIC EmulatorHost ImGui)
endif()

if(EXODUS_BUILD_LIBRETRO)
	# Put the modules in the core too
	set(builtInModules "${CMAKE_CURRENT_BINARY_DIR}/BuiltInModules.cpp")
	set(moduleData "")
	set(moduleList "")
	set(moduleCount 0)
	foreach(name "Sega Mega Drive 1600.xml" "Sega Mega Drive 3 Button Controller.xml" "Sega Mega Drive 6 Button Controller.xml")
		set(module "${EXODUS_DIR}/Data/Modules/${name}")
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${module}")
		file(READ "${module}" data HEX)
		string(REGEX REPLACE "(..)" "0x\\1," data "${data}")
		string(APPEND moduleData "static const unsigned char Module${moduleCount}[] = {${data}};\n")
		string(APPEND moduleList "\t{\"${name}\", Module${moduleCount}, sizeof(Module${moduleCount})},\n")
		math(EXPR moduleCount "${moduleCount} + 1")
	endforeach()
	file(CONFIGURE OUTPUT "${builtInModules}" @ONLY CONTENT "// The build creates this from Data/Modules
#include \"BuiltInFiles.h\"
@moduleData@const BuiltInModule BuiltInModules[] =
{
@moduleList@};
const size_t BuiltInModuleCount = @moduleCount@;
")

	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/Libretro/*.cpp")
	# ImGui's OpenGL functions come from the frontend, so this doesn't need to link with OpenGL
	add_library(exodus_libretro MODULE ${sources} "${builtInModules}" "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp")
	foreach(plugin ${EXODUS_PLUGINS})
		target_link_libraries(exodus_libretro PRIVATE ${plugin}-builtin)
		target_sources(exodus_libretro PRIVATE $<TARGET_OBJECTS:${plugin}-builtin>)
	endforeach()
	target_link_libraries(exodus_libretro PRIVATE DebuggerWindows)
	target_include_directories(exodus_libretro PRIVATE "${EXODUS_DIR}/Platform/Libretro")
	target_compile_definitions(exodus_libretro PRIVATE EXODUS_LIBRETRO_VERSION="2.1")
	target_link_options(exodus_libretro PRIVATE LINKER:--no-undefined "LINKER:--version-script=${EXODUS_DIR}/Platform/Libretro/exports.map")
	set_target_properties(exodus_libretro PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
	set_property(TARGET exodus_libretro APPEND PROPERTY LINK_DEPENDS "${EXODUS_DIR}/Platform/Libretro/exports.map")
	configure_file("${EXODUS_DIR}/Platform/Libretro/exodus_libretro.info" "${CMAKE_BINARY_DIR}/exodus_libretro.info" COPYONLY)

	exodus_program(exodus-libretro-test Tests/LibretroTest.cpp)
	add_dependencies(exodus-libretro-test exodus_libretro)
	add_test(NAME libretro COMMAND exodus-libretro-test)
	find_package(OpenGL COMPONENTS EGL OpenGL)
	if(TARGET OpenGL::EGL AND TARGET OpenGL::OpenGL)
		exodus_program(exodus-libretro-debugger-test Tests/LibretroDebuggerTest.cpp)
		target_link_libraries(exodus-libretro-debugger-test PRIVATE OpenGL::EGL OpenGL::OpenGL)
		add_dependencies(exodus-libretro-debugger-test exodus_libretro)
		add_test(NAME libretro-debugger COMMAND exodus-libretro-debugger-test)
		set_tests_properties(libretro-debugger PROPERTIES SKIP_RETURN_CODE 77)
	endif()
endif()

if(EXODUS_BUILD_SDL)
	find_package(SDL3 REQUIRED)
	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/Platform/SDL/*.cpp")
	exodus_program(exodus ${sources} "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp" "${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp")
	target_link_libraries(exodus PRIVATE DebuggerWindows SDL3::SDL3)
endif()
