#pragma once

#include <stdint.h>

/** Ograničenje izlazne propusnosti DRR niti; koristi ga samo ta nit. */
struct Throttle
{
    uint64_t rateBps;       /**< bajtova u sekundi, 0 = bez ograničenja */
    uint64_t start;         /**< QPC početka merenja, 0 = još nije počelo */
    uint64_t sentBytes;     /**< poslato od start */
};

/** Postavlja propusnost i poništava merenje. */
void ThrottleInit(Throttle* t, uint64_t rateBps);

/** Počinje merenje iznova (posle perioda bez poruka). */
void ThrottleReset(Throttle* t);

/** Koliko ms treba sačekati da sentBytes za elapsedMs ne pređe rateBps (rateBps > 0). */
uint64_t ThrottleDelayMs(uint64_t rateBps, uint64_t sentBytes, uint64_t elapsedMs);

/** Uračunava poslatu poruku i čeka koliko treba; false ako je hStop signaliziran. */
bool ThrottleWait(Throttle* t, int size, void* hStop);
