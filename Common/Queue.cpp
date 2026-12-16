#include "Queue.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

bool QueueInit(Queue* q, int capacity)
{
    if (q == NULL)
        return false;

    memset(q, 0, sizeof(*q));
    if (capacity <= 0)
        return false;

    q->buffer = (Message*)calloc((size_t)capacity, sizeof(Message));
    if (q->buffer == NULL)
        return false;

    q->semFree = CreateSemaphore(NULL, capacity, capacity, NULL);
    if (q->semFree == NULL)
    {
        free(q->buffer);
        q->buffer = NULL;
        return false;
    }

    q->capacity = capacity;
    InitializeCriticalSection(&q->cs);
    return true;
}

void QueueDestroy(Queue* q)
{
    if (q == NULL || q->buffer == NULL)
        return;

    // poruke koje su ostale u redu: oslobodi njihove podatke
    for (int i = 0; i < q->count; i++)
        free(q->buffer[(q->head + i) % q->capacity].data);

    DeleteCriticalSection(&q->cs);
    CloseHandle(q->semFree);
    free(q->buffer);
    memset(q, 0, sizeof(*q));
}

SlotResult QueueReserveSlot(Queue* q, HANDLE hStop, DWORD timeoutMs)
{
    // hStop je na indeksu 0: kad su signalizirani i stop i slobodno mesto, WaitForMultipleObjects vraća stop
    const DWORD MAX_WAIT_HANDLES = 2;   // stop event + semafor
    HANDLE handles[MAX_WAIT_HANDLES];
    DWORD n = 0;
    if (hStop != NULL)
        handles[n++] = hStop;
    handles[n++] = q->semFree;

    DWORD r = WaitForMultipleObjects(n, handles, FALSE, timeoutMs);
    if (r == WAIT_TIMEOUT)
        return SLOT_TIMEOUT;
    if (hStop != NULL && r == WAIT_OBJECT_0)
        return SLOT_STOPPED;
    if (r == WAIT_OBJECT_0 + (n - 1))
        return SLOT_ACQUIRED;
    return SLOT_ERROR;
}

bool QueueEnqueue(Queue* q, const Message* m)
{
    EnterCriticalSection(&q->cs);
    if (q->count == q->capacity)
    {
        LeaveCriticalSection(&q->cs);
        return false;
    }
    q->buffer[q->tail] = *m;
    q->tail = (q->tail + 1) % q->capacity;
    q->count++;
    LeaveCriticalSection(&q->cs);
    return true;
}

DequeueResult QueueDequeueIfFits(Queue* q, int maxSize, Message* out)
{
    EnterCriticalSection(&q->cs);
    if (q->count == 0)
    {
        LeaveCriticalSection(&q->cs);
        return DEQUEUE_EMPTY;
    }
    if (q->buffer[q->head].size > maxSize)
    {
        LeaveCriticalSection(&q->cs);
        return DEQUEUE_TOO_BIG;
    }
    *out = q->buffer[q->head];
    memset(&q->buffer[q->head], 0, sizeof(Message));
    q->head = (q->head + 1) % q->capacity;
    q->count--;
    LeaveCriticalSection(&q->cs);

    // mesto se vraća van CS: pošiljalac koji se probudi ne mora odmah da čeka na CS
    ReleaseSemaphore(q->semFree, 1, NULL);
    return DEQUEUE_OK;
}

DequeueResult QueueDequeue(Queue* q, Message* out)
{
    return QueueDequeueIfFits(q, INT_MAX, out);
}

int QueueCount(Queue* q)
{
    EnterCriticalSection(&q->cs);
    int n = q->count;
    LeaveCriticalSection(&q->cs);
    return n;
}

bool QueueIsEmpty(Queue* q)
{
    return QueueCount(q) == 0;
}
