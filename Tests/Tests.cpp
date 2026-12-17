#include "TestFramework.h"
#include "QueueTests.h"
#include "HashMapTests.h"
#include "NetUtilTests.h"

int g_testsRun = 0;
int g_testsFailed = 0;
int g_failedChecks = 0;

int main()
{
    RunQueueTests();
    RunHashMapTests();
    RunNetUtilTests();

    printf("\nTestova: %d, palo: %d\n", g_testsRun, g_testsFailed);
    return g_testsFailed == 0 ? 0 : 1;
}
