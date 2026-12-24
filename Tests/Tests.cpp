#include "TestFramework.h"
#include "QueueTests.h"
#include "HashMapTests.h"
#include "NetUtilTests.h"
#include "FifoQueueTests.h"
#include "DispatcherTests.h"
#include "MessageIoTests.h"
#include "Service2Tests.h"
#include "ProtocolTests.h"
#include "TimingTests.h"
#include "IngressTests.h"
#include "DrrTests.h"
#include "SchedulerTests.h"

int g_testsRun = 0;
int g_testsFailed = 0;
int g_failedChecks = 0;

int main()
{
    RunQueueTests();
    RunHashMapTests();
    RunNetUtilTests();
    RunFifoQueueTests();
    RunDispatcherTests();
    RunMessageIoTests();
    RunService2Tests();
    RunProtocolTests();
    RunTimingTests();
    RunIngressTests();
    RunDrrTests();
    RunSchedulerTests();

    printf("\nTestova: %d, palo: %d\n", g_testsRun, g_testsFailed);
    return g_testsFailed == 0 ? 0 : 1;
}
