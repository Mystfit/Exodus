# Builds the emulation core and a test program without a user interface. The user interface isn't supported on Linux.
#     cmake -S Platform/Linux -B build-linux -G Ninja -DCMAKE_CXX_COMPILER=clang++ && cmake --build build-linux
cmake_minimum_required(VERSION 3.20)
project(ExodusLinux CXX)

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
set(WIN32COMPAT_DIR "${EXODUS_DIR}/Platform/MacOS/Win32Compat")

# The Linux directory must come first, as it replaces some of the headers from the macOS port
add_library(ExodusCommon INTERFACE)
target_include_directories(ExodusCommon INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/Compat/include" "${WIN32COMPAT_DIR}/include"
	"${EXODUS_DIR}/Support Libraries" "${EXODUS_DIR}/ExodusSDK" "${EXODUS_DIR}/Devices")
target_compile_definitions(ExodusCommon INTERFACE _STATICLIB EX_DLLINTERFACE UNICODE _UNICODE)
target_compile_options(ExodusCommon INTERFACE -fms-extensions -w)
target_link_libraries(ExodusCommon INTERFACE Threads::Threads)

function(exodus_library name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/${directory}/*.cpp")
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
# They refer to user interface functions which don't exist here. This is only safe because nothing calls them.
function(exodus_plugin name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${EXODUS_DIR}/${directory}/*.cpp")
	list(FILTER sources EXCLUDE REGEX "System/(OldDataRemapTable|VideoBuffer)\\.cpp$")
	add_library(${name} MODULE ${sources})
	target_link_libraries(${name} PRIVATE ${ARGN})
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

add_executable(exodus-headless Headless/Main.cpp Headless/SilentAudio.cpp "${WIN32COMPAT_DIR}/src/Kernel.cpp"
	"${EXODUS_DIR}/Exodus/DeviceInfo.cpp" "${EXODUS_DIR}/Exodus/SystemInfo.cpp")
target_include_directories(exodus-headless PRIVATE "${EXODUS_DIR}/Exodus" "${WIN32COMPAT_DIR}/src")
target_compile_definitions(exodus-headless PRIVATE EXODUS_MODULE_DIR="${EXODUS_DIR}/Data/Modules")
target_link_libraries(exodus-headless PRIVATE SystemInterface HierarchicalStorage ThreadLib Stream ${CMAKE_DL_LIBS})
target_link_options(exodus-headless PRIVATE -rdynamic LINKER:--unresolved-symbols=ignore-all LINKER:-z,lazy)
get_property(EXODUS_PLUGINS GLOBAL PROPERTY EXODUS_PLUGINS)
add_dependencies(exodus-headless ${EXODUS_PLUGINS})
