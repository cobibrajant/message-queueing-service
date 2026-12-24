#pragma once

#include "Constants.h"
#include "Queue.h"

/** Stanje Deficit Round Robin raspoređivača nad redovima po prioritetu; koristi ga samo jedna nit. */
struct Drr
{
    Queue* queues;              /**< NUM_PRIO redova, vlasnik je pozivalac */
    int quantum[NUM_PRIO];      /**< bajtova koje red dobija po krugu, > 0 */
    int deficit[NUM_PRIO];      /**< neiskorišćen kvantum reda u bajtovima */
};

/** Obrađuje skinutu poruku i preuzima m->data; false prekida krug. */
typedef bool (*DrrEmit)(void* context, Message* m);

/** Vezuje raspoređivač za redove i kvantume; deficiti su 0. */
void DrrInit(Drr* d, Queue* queues, const int quantum[NUM_PRIO]);

/** Jedan DRR krug: redom po prioritetu šalje poruke dok staju u deficit; false ako je emit prekinuo krug. */
bool DrrRound(Drr* d, DrrEmit emit, void* context);

/** True ako bar jedan red ima poruku. */
bool DrrHasWork(Drr* d);
