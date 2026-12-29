// A minimal test runner for the Win32 compatibility layer. Each test is a function which is run in the order of definition.
#ifndef __WIN32COMPAT_TEST_H__
#define __WIN32COMPAT_TEST_H__
#include <stdio.h>
#include <vector>

struct Test { const char* name; void (*function)(); };
inline std::vector<Test>& Tests() { static std::vector<Test> tests; return tests; }
inline int& FailureCount() { static int count = 0; return count; }
struct TestRegistration { TestRegistration(const char* name, void (*function)()) { Tests().push_back(Test{name, function}); } };

#define TEST(name) static void name(); static TestRegistration name##Registration(#name, name); static void name()
#define CHECK(condition) do { if (!(condition)) { ++FailureCount(); fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); } } while (false)

int main()
{
	for (const Test& test : Tests())
	{
		int previousFailures = FailureCount();
		test.function();
		printf("%s %s\n", (FailureCount() == previousFailures)? "pass": "FAIL", test.name);
	}
	return (FailureCount() == 0)? 0: 1;
}

#endif
