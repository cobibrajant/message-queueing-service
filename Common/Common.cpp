/**
 * @file Common.cpp
 * @brief Ulazna tačka biblioteke Common. Ovde se dodaju provere konstanti; moduli (Queue, HashMap, Protocol,
 *        NetUtil, Timing) dobijaju svoje .h/.cpp fajlove.
 */

#include "Constants.h"

static_assert(HDR_SIZE == 4 + 4 + 4 + 8, "HDR_SIZE mora da odgovara zaglavlju: 3 x int32 + uint64");
static_assert(NUM_PRIO > 0, "mora postojati bar jedan prioritet");
