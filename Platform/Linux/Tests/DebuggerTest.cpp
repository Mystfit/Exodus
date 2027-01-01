// Checks stepping, breakpoints and watchpoints for both processors through EmulatorHost, using a generated ROM. With --frames, this runs
// the system one frame at a time, as the libretro core does.
#include "../../Common/EmulatorHost.h"
#include "TestROM.h"
#include <stdio.h>
#include <unistd.h>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

static unsigned int failureCount = 0;
static bool runInFrames = false;
#define CHECK(condition) do { if (!(condition)) { ++failureCount; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

//----------------------------------------------------------------------------------------------------------------------
// Test ROM
//----------------------------------------------------------------------------------------------------------------------
// Addresses of instructions in the ROM, filled in when it's built
static struct { unsigned int loop, afterCall, wait, dbf, afterWait, routine, routineCall, routineReturn, inner, innerReturn, handler, handlerReturn; } address;

// Z80 code, and the address of each instruction
static const unsigned char z80Code[] = {
	0x31, 0x00, 0x20,  // 00: ld sp,2000h
	0x3A, 0x00, 0x10,  // 03: ld a,(1000h)
	0x3C,              // 06: inc a
	0x32, 0x00, 0x10,  // 07: ld (1000h),a
	0xCD, 0x10, 0x00,  // 0A: call 0010h
	0xC3, 0x03, 0x00,  // 0D: jp 0003h
	0x04,              // 10: inc b
	0xC9};             // 11: ret
static const std::map<unsigned int, unsigned int> z80NextAddresses = {{0x00, 0x03}, {0x03, 0x06}, {0x06, 0x07}, {0x07, 0x0A}, {0x0A, 0x10}, {0x0D, 0x03}, {0x10, 0x11}, {0x11, 0x0D}};

// MOVEM instructions, and how many cycles each should take. These are from table 8-10 in the M68000 User's Manual. Different numbers of registers
// use the same type of instruction.
struct TimedInstruction
{
	unsigned int opcode;
	unsigned int registers;
	unsigned int cycles;
	unsigned int address;
};
static std::vector<TimedInstruction> timedInstructions = {
	{0x48E7, 0xC000, 8 + (8 * 2), 0},  // movem.l d0-d1,-(sp)
	{0x4CDF, 0x0003, 12 + (8 * 2), 0}, // movem.l (sp)+,d0-d1
	{0x48E7, 0xF080, 8 + (8 * 5), 0},  // movem.l d0-d3/a0,-(sp)
	{0x4CDF, 0x010F, 12 + (8 * 5), 0}, // movem.l (sp)+,d0-d3/a0
	{0x48A7, 0xE000, 8 + (4 * 3), 0},  // movem.w d0-d2,-(sp)
	{0x4C9F, 0x0007, 12 + (4 * 3), 0}, // movem.w (sp)+,d0-d2
	{0x48A7, 0xFE00, 8 + (4 * 7), 0},  // movem.w d0-d6,-(sp)
	{0x4C9F, 0x007F, 12 + (4 * 7), 0}, // movem.w (sp)+,d0-d6
};

static void WriteTestROM(const std::string& path)
{
	const unsigned int ram = 0xFF0000;
	auto getAddress = [](const ROMBuilder& rom) { return 0x200 + (unsigned int)rom.GetPosition(); };

	// The addresses are used before they're known, so build it twice
	for (unsigned int pass = 0; pass < 2; ++pass)
	{
		ROMBuilder rom;

		// Copy the code to the Z80, and start it
		rom.Word(0x33FC); rom.Word(0x0100); rom.Long(0xA11100);
		rom.Word(0x33FC); rom.Word(0x0100); rom.Long(0xA11200);
		rom.Wait(100);
		for (unsigned int i = 0; i < sizeof(z80Code); ++i) rom.WriteByte(0xA00000 + i, z80Code[i]);
		rom.Word(0x33FC); rom.Word(0x0000); rom.Long(0xA11200);
		rom.Wait(100);
		rom.Word(0x33FC); rom.Word(0x0000); rom.Long(0xA11100);
		rom.Word(0x33FC); rom.Word(0x0100); rom.Long(0xA11200);

		// Turn on the vertical interrupt
		rom.Word(0x33FC); rom.Word(0x8164); rom.Long(0xC00004);
		rom.Word(0x46FC); rom.Word(0x2000);

		address.loop = getAddress(rom);
		rom.Call(address.routine);
		address.afterCall = getAddress(rom);
		rom.WriteByte(ram + 0x10, 0x55);
		address.wait = getAddress(rom);
		rom.Wait(20);
		address.dbf = address.wait + 4;
		address.afterWait = getAddress(rom);
		rom.Increment(ram + 0x11);
		for (TimedInstruction& instruction : timedInstructions)
		{
			instruction.address = getAddress(rom);
			rom.Word(instruction.opcode); rom.Word(instruction.registers);
		}
		rom.Jump(address.loop - 0x200);

		address.routine = getAddress(rom);
		rom.Increment(ram + 0x12);
		address.routineCall = getAddress(rom);
		rom.Call(address.inner);
		address.routineReturn = getAddress(rom);
		rom.Return();

		address.inner = getAddress(rom);
		rom.Increment(ram + 0x13);
		address.innerReturn = getAddress(rom);
		rom.Return();

		address.handler = getAddress(rom);
		rom.Increment(ram + 0x14);
		address.handlerReturn = getAddress(rom);
		rom.Word(0x4E73);
		if (pass == 1) rom.Save(path, "JUE", 0, address.handler);
	}
}

//----------------------------------------------------------------------------------------------------------------------
// Helpers
//----------------------------------------------------------------------------------------------------------------------
static bool WaitForStop(EmulatorHost& host)
{
	std::chrono::steady_clock::time_point endTime = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (host.IsRunning())
	{
		if (std::chrono::steady_clock::now() > endTime)
		{
			host.Stop();
			return false;
		}
		if (runInFrames)
		{
			host.RunFrame();
			continue;
		}
		std::this_thread::sleep_for(std::chrono::microseconds(100));
	}
	return true;
}

static IBreakpoint* AddBreakpoint(IProcessor& processor, unsigned int location)
{
	IBreakpoint* breakpoint = processor.CreateBreakpoint();
	processor.LockBreakpoint(breakpoint);
	breakpoint->SetLocationConditionData1(location);
	breakpoint->SetEnabled(true);
	processor.UnlockBreakpoint(breakpoint);
	return breakpoint;
}

// Steps many times, and checks that each step runs exactly one instruction
static void CheckSteps(EmulatorHost& host, IProcessor& processor, unsigned int count, const std::set<unsigned int>& handlers, const std::map<unsigned int, unsigned int>& nextAddresses)
{
	unsigned int wrongCount = 0;
	unsigned int interruptCount = 0;
	std::map<unsigned int, unsigned int> visited;
	for (unsigned int i = 0; i < count; ++i)
	{
		unsigned int before = processor.GetCurrentPC();
		OpcodeInfo info;
		processor.GetOpcodeInfo(before, info);
		std::list<IProcessor::CallStackEntry> callStack = processor.GetCallStack();
		host.StepInto(processor);
		unsigned int after = processor.GetCurrentPC();
		++visited[after];
		std::set<unsigned int> targets = info.GetResultantPCLocations();
		if (nextAddresses.count(before) != 0)
		{
			targets.insert(nextAddresses.at(before));
		}
		if (handlers.count(after) != 0)
		{
			++interruptCount;
		}
		else if ((targets.count(after) == 0) && (callStack.empty() || (callStack.front().returnAddress != after)))
		{
			++wrongCount;
			if (wrongCount < 5) printf("step %u: %X -> %X\n", i, before, after);
		}
	}
	printf("%u steps: %u wrong, %u interrupts, %u addresses\n", count, wrongCount, interruptCount, (unsigned int)visited.size());
	CHECK(wrongCount == 0);
}

//----------------------------------------------------------------------------------------------------------------------
int main(int argc, char** argv)
{
	runInFrames = (argc > 1) && (std::string(argv[1]) == "--frames");
	std::wcout.setstate(std::ios_base::failbit);
	std::filesystem::path programDirectory = std::filesystem::canonical("/proc/self/exe").parent_path();
	char directory[] = "/tmp/exodus-test-XXXXXX";
	CHECK(mkdtemp(directory) != nullptr);
	std::string romPath = std::string(directory) + "/debugger.bin";
	WriteTestROM(romPath);

	EmulatorHost::Configuration configuration;
	configuration.pluginDirectory = programDirectory.string() + "/plugins";
	configuration.moduleDirectory = programDirectory.string() + "/Modules";
	configuration.dataDirectory = std::string(directory) + "/data";
	configuration.enableThrottling = false;
	configuration.runInFrames = runInFrames;
	EmulatorHost* host = new EmulatorHost(configuration);
	if (!host->Start() || !host->LoadROM(romPath))
	{
		printf("%s\n", host->GetErrorMessage().c_str());
		return 1;
	}
	std::vector<IProcessor*> processors = host->GetProcessors();
	CHECK(processors.size() == 2);
	IProcessor& m68000 = *processors[(processors[0]->GetAddressBusWidth() > 16)? 0: 1];
	IProcessor& z80 = *processors[(processors[0]->GetAddressBusWidth() > 16)? 1: 0];

	// Run to an address before anything else has happened
	host->RunTo(m68000, address.loop);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.loop));

	// Step into, over and out of routines
	host->StepInto(m68000);
	CHECK(!host->IsRunning() && (m68000.GetCurrentPC() == address.routine));
	host->StepInto(m68000);
	CHECK(m68000.GetCurrentPC() == address.routineCall);
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineReturn));
	host->StepOut(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.afterCall));
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.wait));
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.dbf));
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.afterWait));
	host->RunTo(m68000, address.inner);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.inner));
	host->StepOut(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineReturn));

	// Breakpoints stop each time around the loop, and everything can continue from them
	IBreakpoint* breakpoint = AddBreakpoint(m68000, address.routineCall);
	for (unsigned int i = 0; i < 50; ++i)
	{
		host->Run();
		CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));
	}
	CHECK(breakpoint->GetHitCounter() >= 50);
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineReturn));
	host->Run();
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));
	host->StepOut(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.afterCall));
	host->RunTo(m68000, address.loop);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.loop));

	// Stepping over a call still stops at a breakpoint inside it
	host->StepOver(m68000);
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));

	// Step one processor while the other is waiting at a breakpoint
	for (unsigned int i = 0; i < 200; ++i) host->StepInto(z80);
	IBreakpoint* z80Breakpoint = AddBreakpoint(z80, 0x10);
	for (unsigned int i = 0; i < 200; ++i) host->StepInto(m68000);
	for (unsigned int i = 0; i < 50; ++i)
	{
		host->Run();
		CHECK(WaitForStop(*host));
		CHECK((z80.GetCurrentPC() == 0x10) || (m68000.GetCurrentPC() == address.routineCall));
	}
	m68000.DeleteBreakpoint(breakpoint);
	host->Run();
	CHECK(WaitForStop(*host) && (z80.GetCurrentPC() == 0x10));
	host->StepOut(z80);
	CHECK(WaitForStop(*host) && (z80.GetCurrentPC() == 0x0D));
	host->RunTo(z80, 0x0A);
	CHECK(WaitForStop(*host) && (z80.GetCurrentPC() == 0x0A));
	z80.DeleteBreakpoint(z80Breakpoint);
	host->StepOver(z80);
	CHECK(WaitForStop(*host) && (z80.GetCurrentPC() == 0x0D));

	// Watchpoints stop at the instruction which uses the memory
	IWatchpoint* watchpoint = m68000.CreateWatchpoint();
	m68000.LockWatchpoint(watchpoint);
	watchpoint->SetLocationConditionData1(0xFF0010);
	watchpoint->SetOnRead(false);
	watchpoint->SetOnWrite(true);
	watchpoint->SetEnabled(true);
	m68000.UnlockWatchpoint(watchpoint);
	for (unsigned int i = 0; i < 50; ++i)
	{
		host->Run();
		CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.afterCall));
	}
	m68000.DeleteWatchpoint(watchpoint);

	// A counter can stop at only some of the hits, and works before it's been set
	breakpoint = AddBreakpoint(m68000, address.routineCall);
	breakpoint->SetBreakOnCounter(true);
	host->Run();
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));
	breakpoint->SetBreakCounter(10);
	breakpoint->SetHitCounter(0);
	host->Run();
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall) && (breakpoint->GetHitCounter() == 10));
	breakpoint->SetBreakOnCounter(false);

	// The trace log has each instruction once, even though stopping goes back to before it was going to. Changing the length before
	// each run checks that the log is still long enough.
	m68000.SetTraceEnabled(true);
	for (unsigned int length = 500; length < 5000; length += 500)
	{
		m68000.SetTraceLength(length);
		m68000.ClearTraceLog();
		unsigned int runCount = 5;
		for (unsigned int i = 0; i < runCount; ++i)
		{
			host->Run();
			CHECK(WaitForStop(*host));
		}
		std::vector<IProcessor::TraceLogEntry> trace = m68000.GetTraceLog();
		unsigned int hitCount = 0;
		unsigned int emptyCount = 0;
		unsigned int repeatedCount = 0;
		for (size_t i = 0; i < trace.size(); ++i)
		{
			hitCount += (trace[i].address == address.routineCall)? 1: 0;
			emptyCount += (trace[i].address == 0)? 1: 0;
			repeatedCount += ((i > 0) && (trace[i].currentTime <= trace[i - 1].currentTime))? 1: 0;
		}
		CHECK((hitCount == runCount) && (emptyCount == 0) && (repeatedCount == 0));
	}
	m68000.SetTraceEnabled(false);

	// Check how long instructions take. An interrupt can come after one of them, so only use those which the next one follows.
	std::vector<IProcessor::TraceLogEntry> timedTrace = m68000.GetTraceLog();
	for (const TimedInstruction& instruction : timedInstructions)
	{
		unsigned int checkedCount = 0;
		for (size_t i = 1; i < timedTrace.size(); ++i)
		{
			if ((timedTrace[i - 1].address != instruction.address) || (timedTrace[i].address != (instruction.address + 4))) continue;
			CHECK((timedTrace[i].currentCycle - timedTrace[i - 1].currentCycle) == instruction.cycles);
			++checkedCount;
		}
		CHECK(checkedCount > 0);
	}

	// Breakpoints can be saved by themselves, and still work after they're loaded. Other settings don't change.
	std::string breakpointsPath = std::string(directory) + "/breakpoints/test.xml";
	watchpoint = z80.CreateWatchpoint();
	z80.LockWatchpoint(watchpoint);
	watchpoint->SetName(L"Watch & wait");
	watchpoint->SetLocationConditionData1(0x1234);
	watchpoint->SetEnabled(false);
	z80.UnlockWatchpoint(watchpoint);
	CHECK(host->SaveBreakpoints(breakpointsPath));
	m68000.DeleteBreakpoint(breakpoint);
	z80.DeleteWatchpoint(watchpoint);
	m68000.SetTraceLength(123);
	CHECK(host->LoadBreakpoints(breakpointsPath));
	CHECK((m68000.GetTraceLength() == 123) && (m68000.GetBreakpointList().Get().size() == 1) && (z80.GetWatchpointList().Get().size() == 1));
	watchpoint = z80.GetWatchpointList().Get().front();
	CHECK((watchpoint->GetName().Get() == L"Watch & wait") && (watchpoint->GetLocationConditionData1() == 0x1234) && !watchpoint->GetEnabled());
	host->Run();
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));

	// A debugger state has everything
	std::string statePath = std::string(directory) + "/debugger.zip";
	CHECK(host->SaveState(statePath, true));
	CHECK(host->LoadBreakpoints(std::string(directory) + "/missing.xml") && m68000.GetBreakpointList().Get().empty() && z80.GetWatchpointList().Get().empty());
	m68000.SetTraceLength(456);
	CHECK(host->LoadState(statePath, true));
	CHECK(!host->LoadBreakpoints(statePath) && m68000.GetBreakpointList().Get().empty());
	CHECK(host->LoadState(statePath, true));
	CHECK((m68000.GetTraceLength() == 123) && (m68000.GetBreakpointList().Get().size() == 1) && (z80.GetWatchpointList().Get().size() == 1));
	host->Run();
	CHECK(WaitForStop(*host) && (m68000.GetCurrentPC() == address.routineCall));

	// There's no file when there aren't any
	m68000.DeleteBreakpoint(m68000.GetBreakpointList().Get().front());
	z80.DeleteWatchpoint(z80.GetWatchpointList().Get().front());
	CHECK(host->SaveBreakpoints(breakpointsPath) && !std::filesystem::exists(breakpointsPath) && host->SaveBreakpoints(breakpointsPath));

	CheckSteps(*host, m68000, 15000, {address.handler}, {});
	CheckSteps(*host, z80, 2000, {}, z80NextAddresses);

	// Nothing is left behind which would stop it
	host->Run();
	for (unsigned int i = 0; runInFrames && (i < 20); ++i)
	{
		CHECK(host->RunFrame() && host->IsRunning());
	}
	std::this_thread::sleep_for(std::chrono::milliseconds(runInFrames? 0: 300));
	CHECK(host->IsRunning());

	// Running a frame while paused doesn't continue afterwards
	host->Stop();
	CHECK(host->RunFrame() && !host->IsRunning());
	host->Shutdown();

	std::filesystem::remove_all(directory);
	printf((failureCount == 0)? "All debugger tests passed\n": "%u debugger tests failed\n", failureCount);
	fflush(nullptr);
	_exit((failureCount == 0)? 0: 1);
}
