#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "Message.h"

/** Ograničen FIFO red (kružni bafer) bezbedan za više niti; koristiti QueueXxx funkcije, ne polja. */
struct Queue
{
    Message* buffer;        /**< niz od `capacity` poruka */
    int capacity;
    int head, tail, count;
    CRITICAL_SECTION cs;    /**< štiti head, tail, count i buffer */
    HANDLE semFree;         /**< slobodna mesta, početno capacity */
};

/** Rezultat QueueReserveSlot(). */
enum SlotResult
{
    SLOT_ACQUIRED = 0,  /**< mesto rezervisano */
    SLOT_STOPPED,       /**< stop event signaliziran, mesto nije rezervisano */
    SLOT_TIMEOUT,       /**< isteklo vreme, mesto nije rezervisano */
    SLOT_ERROR
};

/** Rezultat QueueDequeue() i QueueDequeueIfFits(). */
enum DequeueResult
{
    DEQUEUE_OK = 0,
    DEQUEUE_EMPTY,
    DEQUEUE_TOO_BIG     /**< prva poruka je veća od maxSize, ostaje u redu */
};

/** Inicijalizuje red; false ako je capacity <= 0 ili nema resursa. */
bool QueueInit(Queue* q, int capacity);

/** Oslobađa poruke zaostale u redu i sve resurse; bezbedno i za neuspešno inicijalizovan ili već uništen red. */
void QueueDestroy(Queue* q);

/** Rezerviše slobodno mesto (hStop može NULL i ima prednost; timeoutMs 0 = samo proveri); upis: QueueReserveSlot pa QueueEnqueue. */
SlotResult QueueReserveSlot(Queue* q, HANDLE hStop, DWORD timeoutMs);

/** Upisuje poruku u rezervisano mesto (red preuzima m->data); false samo ako mesto nije rezervisano i red je pun. */
bool QueueEnqueue(Queue* q, const Message* m);

/** Skida prvu poruku i vraća slobodno mesto. */
DequeueResult QueueDequeue(Queue* q, Message* out);

/** Atomarno skida prvu poruku samo ako je size <= maxSize (DRR: poruka mora da stane u deficit). */
DequeueResult QueueDequeueIfFits(Queue* q, int maxSize, Message* out);

/** Broj poruka u redu. */
int QueueCount(Queue* q);

/** True ako je red prazan. */
bool QueueIsEmpty(Queue* q);
