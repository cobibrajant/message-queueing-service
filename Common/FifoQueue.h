#pragma once

#include "Queue.h"

/** Ograničen FIFO red u kom i proizvođač i potrošač mogu da čekaju: Queue (semFree) + semItems za poruke u redu. */
struct FifoQueue
{
    Queue q;            /**< kružni bafer + CS + semFree (slobodna mesta) */
    HANDLE semItems;    /**< broj poruka spremnih za skidanje, početno 0 */
};

/** Rezultat FifoPush() i FifoPop(). */
enum FifoResult
{
    FIFO_OK = 0,
    FIFO_STOPPED,   /**< stop event signaliziran, ništa nije upisano ni skinuto */
    FIFO_TIMEOUT,   /**< isteklo vreme (pun red pri upisu, prazan pri skidanju) */
    FIFO_ERROR
};

/** Inicijalizuje red; false ako je capacity <= 0 ili nema resursa. */
bool FifoInit(FifoQueue* f, int capacity);

/** Oslobađa poruke zaostale u redu i sve resurse; bezbedno i za neuspešno inicijalizovan ili već uništen red. */
void FifoDestroy(FifoQueue* f);

/** Upisuje poruku, čeka slobodno mesto najviše timeoutMs (0 = bez čekanja); samo uz FIFO_OK red preuzima m->data. */
FifoResult FifoPush(FifoQueue* f, const Message* m, HANDLE hStop, DWORD timeoutMs);

/** Skida prvu poruku, čeka je najviše timeoutMs (hStop može NULL i ima prednost). */
FifoResult FifoPop(FifoQueue* f, Message* out, HANDLE hStop, DWORD timeoutMs);

/** Broj poruka u redu. */
int FifoCount(FifoQueue* f);
