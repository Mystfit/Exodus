# CMake build for Exodus on macOS. The Visual Studio solutions remain the way to build Exodus on Windows.
#
#   cmake -S . -B build-macos -G Ninja
#   cmake --build build-macos
#   open build-macos/Exodus.app
#
# See Platform/MacOS/Readme.md for requirements, and an overview of how the port works.
cmake_minimum_required(VERSION 3.20)
project(Exodus LANGUAGES C CXX)

if(NOT APPLE)
	message(FATAL_ERROR "The CMake build only supports macOS. Use Exodus.sln to build Exodus on Windows.")
endif()
enable_language(OBJCXX)

# The "Build" directory holds files for the Visual Studio projects. The file system is normally case insensitive on
# macOS, so using the common "build" directory would mix the build output with those files.
if("${CMAKE_BINARY_DIR}" MATCHES "/[Bb][Uu][Ii][Ll][Dd]$")
	message(FATAL_ERROR "Please use a different name for the build directory, such as \"build-macos\". \"${CMAKE_BINARY_DIR}\" conflicts with the \"Build\" directory in the repository.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
	set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OBJCXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(EXPAT REQUIRED)
find_package(JPEG REQUIRED)
find_package(PNG REQUIRED)
find_package(TIFF REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(WIN32COMPAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/Win32Compat")
set(RESOURCE_COMPILER "${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/tools/rc2cpp.py")
set(APP_BUNDLE_DIR "${CMAKE_BINARY_DIR}/Exodus.app/Contents")

# Everything that runs on Apple silicon needs to be signed. Each library is signed as part of linking it. Signing them later
# would change files which other targets depend on, causing those targets to be linked again by every build.
function(sign_library target)
	add_custom_command(TARGET ${target} POST_BUILD COMMAND codesign --force --sign - "$<TARGET_FILE:${target}>" VERBATIM)
endfunction()

#-----------------------------------------------------------------------------------------------------------------------
# Win32 compatibility layer
#-----------------------------------------------------------------------------------------------------------------------
file(GLOB WIN32COMPAT_SOURCES CONFIGURE_DEPENDS "${WIN32COMPAT_DIR}/src/*.cpp" "${WIN32COMPAT_DIR}/src/*.mm" "${WIN32COMPAT_DIR}/src/*.h")
add_library(Win32CompatObjects OBJECT ${WIN32COMPAT_SOURCES})
target_include_directories(Win32CompatObjects PUBLIC "${WIN32COMPAT_DIR}/include")
target_compile_definitions(Win32CompatObjects PUBLIC UNICODE _UNICODE GL_SILENCE_DEPRECATION)
target_compile_options(Win32CompatObjects PRIVATE -Wall -fvisibility=hidden $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_link_libraries(Win32CompatObjects PUBLIC Threads::Threads "-framework Cocoa" "-framework CoreText" "-framework AudioToolbox"
	"-framework GameController" "-framework UniformTypeIdentifiers" "-framework OpenGL")

add_library(Win32Compat SHARED $<TARGET_OBJECTS:Win32CompatObjects>)
target_include_directories(Win32Compat PUBLIC "${WIN32COMPAT_DIR}/include")
target_compile_definitions(Win32Compat PUBLIC UNICODE _UNICODE GL_SILENCE_DEPRECATION)
target_link_libraries(Win32Compat PRIVATE Win32CompatObjects PUBLIC "-framework OpenGL")
set_target_properties(Win32Compat PROPERTIES LINKER_LANGUAGE CXX
	LIBRARY_OUTPUT_DIRECTORY "${APP_BUNDLE_DIR}/Frameworks"
	INSTALL_NAME_DIR "@rpath" BUILD_WITH_INSTALL_NAME_DIR ON)
sign_library(Win32Compat)

# These are linked to the objects directly, as the internal functions aren't available from the library.
enable_testing()
function(win32compat_test name)
	list(TRANSFORM ARGN PREPEND "${WIN32COMPAT_DIR}/tests/" OUTPUT_VARIABLE sources)
	add_executable(${name} ${sources} "${WIN32COMPAT_DIR}/tests/Test.h")
	target_compile_options(${name} PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
	target_include_directories(${name} PRIVATE "${WIN32COMPAT_DIR}/src")
	target_link_libraries(${name} PRIVATE Win32CompatObjects)
	add_test(NAME ${name} COMMAND ${name})
endfunction()
win32compat_test(KernelTests KernelTests.cpp)
win32compat_test(DrawingTests DrawingTests.cpp)
win32compat_test(WindowTests WindowTests.cpp TestPasteboard.mm)
win32compat_test(MediaTests MediaTests.cpp)

#-----------------------------------------------------------------------------------------------------------------------
# Common settings
#-----------------------------------------------------------------------------------------------------------------------
add_library(ExodusCommon INTERFACE)
target_link_options(ExodusCommon INTERFACE LINKER:-no_warn_duplicate_libraries)
target_include_directories(ExodusCommon INTERFACE "Support Libraries" ExodusSDK Devices)
target_compile_definitions(ExodusCommon INTERFACE _STATICLIB EX_DLLINTERFACE)
target_link_libraries(ExodusCommon INTERFACE Win32Compat Threads::Threads)
# Several warnings which clang enables by default are triggered by patterns used throughout the existing code
target_compile_options(ExodusCommon INTERFACE -fms-extensions
	-Wno-microsoft -Wno-null-conversion -Wno-conversion-null -Wno-switch -Wno-parentheses-equality
	-Wno-ignored-attributes -Wno-unknown-warning-option -Wno-nonportable-include-path -Wno-deprecated-declarations -Wno-inconsistent-missing-override -Wno-unknown-pragmas -Wno-ignored-pragma-intrinsic)

function(exodus_library name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${directory}/*.cpp")
	add_library(${name} STATIC ${sources})
	target_link_libraries(${name} PUBLIC ExodusCommon ${ARGN})
endfunction()

# Compiles a Windows resource script into a source file, and adds it to the target
function(exodus_resources target script)
	set(output "${CMAKE_CURRENT_BINARY_DIR}/resources/${target}_rc.cpp")
	add_custom_command(OUTPUT "${output}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/resources"
		COMMAND Python3::Interpreter "${RESOURCE_COMPILER}" "${script}" "${output}" "${output}.d"
		DEPENDS "${script}" "${RESOURCE_COMPILER}"
		DEPFILE "${output}.d"
		COMMENT "Compiling resources for ${target}" VERBATIM)
	target_sources(${target} PRIVATE "${output}")
endfunction()

# Exodus plugins are loaded at runtime with dlopen. Plugins may contain unrelated types with the same name, so only the
# entry points are exported. Type information for interfaces is also exported so that dynamic_cast works between plugins.
function(exodus_plugin name directory)
	file(GLOB sources CONFIGURE_DEPENDS "${directory}/*.cpp")
	list(FILTER sources EXCLUDE REGEX "System/(OldDataRemapTable|VideoBuffer)\\.cpp$")
	add_library(${name} MODULE ${sources})
	target_link_libraries(${name} PRIVATE ExodusCommon ${ARGN})
	target_link_options(${name} PRIVATE "LINKER:-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/PluginExports.txt")
	set_target_properties(${name} PROPERTIES PREFIX "" SUFFIX ".dylib"
		LIBRARY_OUTPUT_DIRECTORY "${APP_BUNDLE_DIR}/PlugIns"
		BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@loader_path/../Frameworks")
	sign_library(${name})
	file(GLOB script "${CMAKE_CURRENT_SOURCE_DIR}/${directory}/*.rc")
	if(script)
		exodus_resources(${name} "${script}")
	endif()
	set_property(GLOBAL APPEND PROPERTY EXODUS_PLUGINS ${name})
endfunction()

#-----------------------------------------------------------------------------------------------------------------------
# Support libraries
#-----------------------------------------------------------------------------------------------------------------------
exodus_library(WindowsSupport "Support Libraries/WindowsSupport")
exodus_library(ThreadLib "Support Libraries/ThreadLib" WindowsSupport)
exodus_library(Stream "Support Libraries/Stream" WindowsSupport)
exodus_library(ZIP "Support Libraries/ZIP" Stream ZLIB::ZLIB)
exodus_library(Debug "Support Libraries/Debug" ZIP)
exodus_library(HierarchicalStorage "Support Libraries/HierarchicalStorage" Stream EXPAT::EXPAT)
exodus_library(Image "Support Libraries/Image" Debug Stream JPEG::JPEG PNG::PNG TIFF::TIFF)
exodus_library(AudioStream "Support Libraries/AudioStream" WindowsSupport)
exodus_library(WindowsControls "Support Libraries/WindowsControls" Image Stream WindowsSupport)

#-----------------------------------------------------------------------------------------------------------------------
# SDK
#-----------------------------------------------------------------------------------------------------------------------
exodus_library(DeviceInterface "ExodusSDK/DeviceInterface" WindowsSupport)
exodus_library(ExtensionInterface "ExodusSDK/ExtensionInterface" DeviceInterface)
exodus_library(SystemInterface "ExodusSDK/SystemInterface" ExtensionInterface)
exodus_library(Device "ExodusSDK/Device" DeviceInterface)
exodus_library(Extension "ExodusSDK/Extension" ExtensionInterface)
exodus_library(GenericAccess "ExodusSDK/GenericAccess" ThreadLib)
exodus_library(Processor "ExodusSDK/Processor" Device GenericAccess Stream ThreadLib)

#-----------------------------------------------------------------------------------------------------------------------
# System, devices, and extensions
#-----------------------------------------------------------------------------------------------------------------------
exodus_plugin(System "System" SystemInterface ThreadLib HierarchicalStorage Image ZIP Debug Stream)
# The system isn't a plugin which can be loaded by the user, so keep it apart from the other plugins.
set_target_properties(System PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${APP_BUNDLE_DIR}/Frameworks")

exodus_plugin(315-5313 "Devices/315-5313" Processor GenericAccess Device Image ThreadLib Debug Stream)
exodus_plugin(M68000 "Devices/M68000" Processor GenericAccess Device ThreadLib Debug)
exodus_plugin(MD1600IO "Devices/MD1600IO" Processor GenericAccess Device ThreadLib Debug)
exodus_plugin(Memory "Devices/Memory" Processor GenericAccess Device ThreadLib Debug)
exodus_plugin(SN76489 "Devices/SN76489" Processor GenericAccess Device ThreadLib Debug Stream AudioStream)
exodus_plugin(YM2612 "Devices/YM2612" Processor GenericAccess Device ThreadLib Debug Stream AudioStream)
exodus_plugin(Z80 "Devices/Z80" Processor GenericAccess Device ThreadLib Debug)

foreach(extension 315-5313Menus ExodusSystemMenus GenericAccessMenus M68000Menus MDExtensions MemoryMenus ProcessorMenus SN76489Menus YM2612Menus Z80Menus)
	exodus_plugin(${extension} "Extensions/${extension}" Extension SystemInterface Processor GenericAccess Device WindowsControls HierarchicalStorage Image ZIP ThreadLib Debug Stream)
endforeach()

#-----------------------------------------------------------------------------------------------------------------------
# Main application
#-----------------------------------------------------------------------------------------------------------------------
file(GLOB EXODUS_SOURCES CONFIGURE_DEPENDS "Exodus/*.cpp")
set(EXODUS_ICON "${CMAKE_CURRENT_BINARY_DIR}/Exodus.icns")
add_executable(ExodusApp MACOSX_BUNDLE ${EXODUS_SOURCES} Platform/MacOS/ExodusMain.cpp "${EXODUS_ICON}")
target_link_libraries(ExodusApp PRIVATE ExodusCommon SystemInterface WindowsControls HierarchicalStorage Image ZIP ThreadLib Debug Stream)
exodus_resources(ExodusApp "${CMAKE_CURRENT_SOURCE_DIR}/Exodus/Exodus.rc")
get_property(EXODUS_PLUGINS GLOBAL PROPERTY EXODUS_PLUGINS)
add_dependencies(ExodusApp ${EXODUS_PLUGINS})
set_source_files_properties("${EXODUS_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources GENERATED ON)
set_target_properties(ExodusApp PROPERTIES OUTPUT_NAME Exodus
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
	MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/Info.plist.in"
	BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@executable_path/../Frameworks")

add_custom_command(OUTPUT "${EXODUS_ICON}"
	COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/tools/ico2icns.py" "${CMAKE_CURRENT_SOURCE_DIR}/Exodus/Resources/program.ico" "${EXODUS_ICON}"
	DEPENDS "Exodus/Resources/program.ico" "Platform/MacOS/tools/ico2icns.py" VERBATIM)

# Copy the default modules and workspaces into the bundle, and sign it. This is a separate step after everything else, so that
# it's done when any part of the bundle has changed, even if the executable itself hasn't.
file(GLOB_RECURSE EXODUS_DEFAULTS CONFIGURE_DEPENDS "Data/*")
list(APPEND EXODUS_DEFAULTS "${CMAKE_CURRENT_SOURCE_DIR}/settings.xml")
set(BUNDLE_STAMP "${CMAKE_CURRENT_BINARY_DIR}/ExodusBundle.stamp")
add_custom_command(OUTPUT "${BUNDLE_STAMP}"
	COMMAND "${CMAKE_COMMAND}" -E rm -rf "${APP_BUNDLE_DIR}/Resources/Defaults"
	COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Data" "${APP_BUNDLE_DIR}/Resources/Defaults/Data"
	COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/settings.xml" "${APP_BUNDLE_DIR}/Resources/Defaults/settings.xml"
	COMMAND codesign --force --sign - "${CMAKE_BINARY_DIR}/Exodus.app"
	COMMAND "${CMAKE_COMMAND}" -E touch "${BUNDLE_STAMP}"
	DEPENDS ExodusApp Win32Compat ${EXODUS_PLUGINS} ${EXODUS_DEFAULTS}
	COMMENT "Preparing Exodus.app" VERBATIM)
add_custom_target(ExodusBundle ALL DEPENDS "${BUNDLE_STAMP}")
