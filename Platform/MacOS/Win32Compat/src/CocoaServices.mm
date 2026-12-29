// Win32 compatibility layer - file dialogs, joysticks, and OpenGL. See Platform.h for a description of these functions.
#include "CocoaShared.h"
#import <GameController/GameController.h>
#import <OpenGL/OpenGL.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <mutex>

//----------------------------------------------------------------------------------------------------------------------
// File dialogs
//----------------------------------------------------------------------------------------------------------------------
static NSArray<UTType*>* GetContentTypes(const std::vector<PlatformFileFilter>& filters)
{
	// Returns an empty list if any type of file can be selected
	NSMutableArray<UTType*>* types = [NSMutableArray array];
	for (const PlatformFileFilter& filter : filters)
	{
		for (const std::string& extension : filter.extensions)
		{
			if (extension == "*") return @[];
			UTType* type = [UTType typeWithFilenameExtension:ToNSString(extension)];
			if (type != nil) [types addObject:type];
		}
	}
	return types;
}

static bool RunFilePanel(NSSavePanel* panel, const std::string& directory, std::string& path)
{
	if (!directory.empty())
	{
		// Relative paths are relative to the current directory
		panel.directoryURL = [NSURL fileURLWithPath:ToNSString(directory) isDirectory:YES];
	}
	CancelMouseTracking();
	if (([panel runModal] != NSModalResponseOK) || (panel.URL == nil)) return false;
	path = panel.URL.fileSystemRepresentation;
	return true;
}

bool PlatformShowOpenDialog(const std::vector<PlatformFileFilter>& filters, const std::string& directory, std::string& path)
{
	@autoreleasepool
	{
		NSOpenPanel* panel = [NSOpenPanel openPanel];
		panel.allowedContentTypes = GetContentTypes(filters);
		return RunFilePanel(panel, directory, path);
	}
}

bool PlatformShowSaveDialog(const std::vector<PlatformFileFilter>& filters, const std::string& directory, const std::string& defaultExtension, std::string& path)
{
	@autoreleasepool
	{
		NSSavePanel* panel = [NSSavePanel savePanel];
		NSArray<UTType*>* types = GetContentTypes(filters);
		UTType* defaultType = !defaultExtension.empty()? [UTType typeWithFilenameExtension:ToNSString(defaultExtension)]: nil;
		if (defaultType != nil)
		{
			// The first type is the one which is used when an extension isn't entered
			NSMutableArray<UTType*>* sortedTypes = [NSMutableArray arrayWithObject:defaultType];
			for (UTType* type in types) { if (![type isEqual:defaultType]) [sortedTypes addObject:type]; }
			types = sortedTypes;
		}
		panel.allowedContentTypes = types;
		panel.allowsOtherFileTypes = YES;
		panel.canCreateDirectories = YES;
		return RunFilePanel(panel, directory, path);
	}
}

bool PlatformShowFolderDialog(const std::string& title, const std::string& directory, std::string& path)
{
	@autoreleasepool
	{
		NSOpenPanel* panel = [NSOpenPanel openPanel];
		panel.message = ToNSString(title);
		panel.canChooseFiles = NO;
		panel.canChooseDirectories = YES;
		panel.canCreateDirectories = YES;
		return RunFilePanel(panel, directory, path);
	}
}

void PlatformOpenUrl(const std::string& target)
{
	NSString* text = ToNSString(target);
	NSURL* url = [text containsString:@"://"]? [NSURL URLWithString:text]: [NSURL fileURLWithPath:text];
	if (url != nil) [NSWorkspace.sharedWorkspace openURL:url];
}

//----------------------------------------------------------------------------------------------------------------------
// Joysticks
//----------------------------------------------------------------------------------------------------------------------
static std::mutex joystickMutex;
static NSArray<GCController*>* joysticks = nil;

static void UpdateJoysticks()
{
	std::unique_lock<std::mutex> lock(joystickMutex);
	joysticks = [GCController.controllers copy];
}

void InitializeJoysticks()
{
	for (NSNotificationName name in @[GCControllerDidConnectNotification, GCControllerDidDisconnectNotification])
	{
		[NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification*) { UpdateJoysticks(); }];
	}

	// Game controllers are detected asynchronously, and Exodus only checks for them when it starts.
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, false);
	UpdateJoysticks();
}

PlatformJoystick PlatformGetJoystick(unsigned int index)
{
	PlatformJoystick result = {};
	@autoreleasepool
	{
		std::unique_lock<std::mutex> lock(joystickMutex);
		if ((index >= joysticks.count) || (joysticks[index].extendedGamepad == nil)) return result;
		GCExtendedGamepad* gamepad = joysticks[index].extendedGamepad;
		result.connected = true;
		result.name = ToWideString((joysticks[index].vendorName != nil)? joysticks[index].vendorName: @"Game controller");

		// The directional pad is combined with the left stick, as Exodus only supports buttons and axes.
		float padX = gamepad.dpad.xAxis.value;
		float padY = gamepad.dpad.yAxis.value;
		result.axes[0] = (padX != 0)? padX: gamepad.leftThumbstick.xAxis.value;
		result.axes[1] = -((padY != 0)? padY: gamepad.leftThumbstick.yAxis.value);
		result.axes[2] = gamepad.rightThumbstick.xAxis.value;
		result.axes[3] = -gamepad.rightThumbstick.yAxis.value;
		result.axes[4] = gamepad.leftTrigger.value;
		result.axes[5] = gamepad.rightTrigger.value;
		GCControllerButtonInput* buttons[] = {gamepad.buttonA, gamepad.buttonB, gamepad.buttonX, gamepad.buttonY, gamepad.leftShoulder, gamepad.rightShoulder, gamepad.buttonOptions, gamepad.buttonMenu, gamepad.leftThumbstickButton, gamepad.rightThumbstickButton};
		for (GCControllerButtonInput* button : buttons)
		{
			if (button.pressed) result.buttons |= 1u << result.buttonCount;
			++result.buttonCount;
		}
	}
	return result;
}

//----------------------------------------------------------------------------------------------------------------------
// OpenGL
//----------------------------------------------------------------------------------------------------------------------
void* PlatformCreateGLContext()
{
	const CGLPixelFormatAttribute attributes[] = {kCGLPFAColorSize, (CGLPixelFormatAttribute)24, kCGLPFAAlphaSize, (CGLPixelFormatAttribute)8, kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute)0};
	CGLPixelFormatObj pixelFormat = nullptr;
	GLint formatCount = 0;
	if ((CGLChoosePixelFormat(attributes, &pixelFormat, &formatCount) != kCGLNoError) || (pixelFormat == nullptr)) return nullptr;
	CGLContextObj context = nullptr;
	CGLError result = CGLCreateContext(pixelFormat, nullptr, &context);
	CGLDestroyPixelFormat(pixelFormat);
	return (result == kCGLNoError)? context: nullptr;
}

void PlatformDestroyGLContext(void* context)
{
	if (CGLGetCurrentContext() == (CGLContextObj)context) CGLSetCurrentContext(nullptr);
	CGLDestroyContext((CGLContextObj)context);
}

bool PlatformMakeGLContextCurrent(void* context) { return (CGLSetCurrentContext((CGLContextObj)context) == kCGLNoError); }
