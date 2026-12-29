// This is a separate source file, as the Windows and Cocoa headers can't both be included by the same one.
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

static NSPasteboard* testPasteboard = nil;
static id GetTestPasteboard(id, SEL) { return testPasteboard; }

// Uses a separate pasteboard for the clipboard, so that the content of the real one isn't changed by running the tests.
void ReplacePasteboard()
{
	testPasteboard = [NSPasteboard pasteboardWithUniqueName];
	method_setImplementation(class_getClassMethod([NSPasteboard class], @selector(generalPasteboard)), (IMP)GetTestPasteboard);
}
