#include "Throttle.h"

#include "Timing.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

const uint64_t MS_PER_SECOND = 1000;
const uint64_t US_PER_MS = 1000;

void ThrottleInit(Throttle* t, uint64_t rateBps)
{
    t->rateBps = rateBps;
    ThrottleReset(t);
}

void ThrottleReset(Throttle* t)
{
    t->start = 0;
    t->sentBytes = 0;
}

uint64_t ThrottleDelayMs(uint64_t rateBps, uint64_t sentBytes, uint64_t elapsedMs)
{
    uint64_t dueMs = sentBytes * MS_PER_SECOND / rateBps;
    return dueMs > elapsedMs ? dueMs - elapsedMs : 0;
}

bool ThrottleWait(Throttle* t, int size, void* hStop)
{
    uint64_t delayMs = 0;
    if (t->rateBps != 0)
    {
        if (t->start == 0)
            t->start = QpcNow();
        t->sentBytes += (uint64_t)size;
        delayMs = ThrottleDelayMs(t->rateBps, t->sentBytes, UsSince(t->start) / US_PER_MS);
    }
    return WaitForSingleObject((HANDLE)hStop, (DWORD)delayMs) != WAIT_OBJECT_0;
}
