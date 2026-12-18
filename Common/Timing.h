#pragma once

#include <stdint.h>

/** Trenutna vrednost QueryPerformanceCounter-a. */
uint64_t QpcNow();

/** Pretvara QPC otkucaje u mikrosekunde za datu frekvenciju (> 0), bez prekoračenja. */
uint64_t QpcToUs(uint64_t ticks, uint64_t frequency);

/** Mikrosekunde protekle od start (vrednost iz QpcNow). */
uint64_t UsSince(uint64_t start);
