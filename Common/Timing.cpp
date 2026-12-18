#include "Timing.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

const uint64_t US_PER_SECOND = 1000000;

uint64_t QpcNow()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint64_t)now.QuadPart;
}

uint64_t QpcToUs(uint64_t ticks, uint64_t frequency)
{
    // cele sekunde i ostatak se množe odvojeno, pa ticks * 1000000 nikad ne prekorači
    return ticks / frequency * US_PER_SECOND + ticks % frequency * US_PER_SECOND / frequency;
}

uint64_t UsSince(uint64_t start)
{
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return QpcToUs(QpcNow() - start, (uint64_t)frequency.QuadPart);
}
