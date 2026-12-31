#include "ThreadLib.h"
#include "LocalTime.h"
#ifndef EXODUS_NO_WIN32
#include "WindowsSupport/WindowsSupport.pkg"
#else
#include <thread>
#ifdef __APPLE__
#include <pthread.h>
#endif
#endif

//----------------------------------------------------------------------------------------------------------------------
void SetCurrentThreadPriority(ThreadPriority priority)
{
#ifndef EXODUS_NO_WIN32
	int threadPriority = THREAD_PRIORITY_NORMAL;
	switch (priority)
	{
	case THREADPRIORITY_IDLE:
		threadPriority = THREAD_PRIORITY_IDLE;
		break;
	case THREADPRIORITY_LOWEST:
		threadPriority = THREAD_PRIORITY_LOWEST;
		break;
	case THREADPRIORITY_LOW:
		threadPriority = THREAD_PRIORITY_BELOW_NORMAL;
		break;
	case THREADPRIORITY_NORMAL:
		threadPriority = THREAD_PRIORITY_NORMAL;
		break;
	case THREADPRIORITY_HIGH:
		threadPriority = THREAD_PRIORITY_ABOVE_NORMAL;
		break;
	case THREADPRIORITY_HIGHEST:
		threadPriority = THREAD_PRIORITY_HIGHEST;
		break;
	case THREADPRIORITY_CRITICAL:
		threadPriority = THREAD_PRIORITY_TIME_CRITICAL;
		break;
	}
	SetThreadPriority(GetCurrentThread(), threadPriority);
#elif defined(__APPLE__)
	qos_class_t qosClass = QOS_CLASS_USER_INITIATED;
	switch (priority)
	{
	case THREADPRIORITY_IDLE:
		qosClass = QOS_CLASS_BACKGROUND;
		break;
	case THREADPRIORITY_LOWEST:
	case THREADPRIORITY_LOW:
		qosClass = QOS_CLASS_UTILITY;
		break;
	case THREADPRIORITY_NORMAL:
	case THREADPRIORITY_HIGH:
		qosClass = QOS_CLASS_USER_INITIATED;
		break;
	case THREADPRIORITY_HIGHEST:
	case THREADPRIORITY_CRITICAL:
		qosClass = QOS_CLASS_USER_INTERACTIVE;
		break;
	}
	pthread_set_qos_class_self_np(qosClass, 0);
#else
	// Linux only allows a privileged process to raise the priority of its threads, so all threads keep the default priority.
	(void)priority;
#endif
}

//----------------------------------------------------------------------------------------------------------------------
void YieldCurrentThread()
{
#ifndef EXODUS_NO_WIN32
	Sleep(0);
#else
	std::this_thread::yield();
#endif
}

//----------------------------------------------------------------------------------------------------------------------
Timestamp GetTimestamp()
{
	return Timestamp(GetCurrentLocalTime());
}
