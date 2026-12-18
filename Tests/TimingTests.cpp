#include "TimingTests.h"
#include "TestFramework.h"
#include "Timing.h"

#include <windows.h>

const uint64_t TEN_MHZ = 10000000;  // uobičajena QPC frekvencija na Windows-u

static void TestConversion()
{
    CHECK(QpcToUs(0, TEN_MHZ) == 0);
    CHECK(QpcToUs(TEN_MHZ, TEN_MHZ) == 1000000);
    CHECK(QpcToUs(15, TEN_MHZ) == 1);               // 1,5 us se zaokružuje naniže
    CHECK(QpcToUs(TEN_MHZ * 3 + 25, TEN_MHZ) == 3000002);
    CHECK(QpcToUs(7, 3) == 2333333);
}

static void TestConversionNoOverflow()
{
    // ticks * 1000000 ne staje u 64 bita; rezultat mora ipak da bude tačan
    const uint64_t seconds = 900000000000ULL;
    CHECK(QpcToUs(seconds * TEN_MHZ + 10, TEN_MHZ) == seconds * 1000000 + 1);
}

static void TestUsSinceMeasuresSleep()
{
    uint64_t start = QpcNow();
    Sleep(50);
    uint64_t us = UsSince(start);
    CHECK(us >= 40000);      // Sleep ima rezoluciju tajmera, pa se dopušta malo ranije buđenje
    CHECK(us < 5000000);
}

void RunTimingTests()
{
    printf("Timing:\n");
    RUN_TEST(TestConversion);
    RUN_TEST(TestConversionNoOverflow);
    RUN_TEST(TestUsSinceMeasuresSleep);
}
