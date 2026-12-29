# CMake build for Exodus on macOS. The Visual Studio solutions remain the way to build Exodus on Windows.
#
#   cmake -S . -B build-macos -G Ninja
#   cmake --build build-macos
#   ctest --test-dir build-macos --output-on-failure
#
# Only the Win32 compatibility layer is built for now.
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

find_package(Threads REQUIRED)

set(WIN32COMPAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Platform/MacOS/Win32Compat")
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
