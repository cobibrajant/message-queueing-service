#include "FifoQueue.h"

#include <string.h>

bool FifoInit(FifoQueue* f, int capacity)
{
    if (f == NULL)
        return false;

    memset(f, 0, sizeof(*f));
    if (!QueueInit(&f->q, capacity))
        return false;

    f->semItems = CreateSemaphore(NULL, 0, capacity, NULL);
    if (f->semItems == NULL)
    {
        QueueDestroy(&f->q);
        return false;
    }
    return true;
}

void FifoDestroy(FifoQueue* f)
{
    if (f == NULL || f->semItems == NULL)
        return;

    QueueDestroy(&f->q);    // oslobađa i podatke zaostalih poruka
    CloseHandle(f->semItems);
    f->semItems = NULL;
}

FifoResult FifoPush(FifoQueue* f, const Message* m, HANDLE hStop, DWORD timeoutMs)
{
    switch (QueueReserveSlot(&f->q, hStop, timeoutMs))
    {
    case SLOT_ACQUIRED:
        break;
    case SLOT_STOPPED:
        return FIFO_STOPPED;
    case SLOT_TIMEOUT:
        return FIFO_TIMEOUT;
    default:
        return FIFO_ERROR;
    }

    // mesto je rezervisano, pa upis ne može da ne uspe; tek posle upisa potrošač sme da se probudi
    QueueEnqueue(&f->q, m);
    ReleaseSemaphore(f->semItems, 1, NULL);
    return FIFO_OK;
}

FifoResult FifoPop(FifoQueue* f, Message* out, HANDLE hStop, DWORD timeoutMs)
{
    // hStop je na indeksu 0: kad su signalizirani i stop i poruka, WaitForMultipleObjects vraća stop
    const DWORD MAX_WAIT_HANDLES = 2;   // stop event + semafor
    HANDLE handles[MAX_WAIT_HANDLES];
    DWORD n = 0;
    if (hStop != NULL)
        handles[n++] = hStop;
    handles[n++] = f->semItems;

    DWORD r = WaitForMultipleObjects(n, handles, FALSE, timeoutMs);
    if (r == WAIT_TIMEOUT)
        return FIFO_TIMEOUT;
    if (hStop != NULL && r == WAIT_OBJECT_0)
        return FIFO_STOPPED;
    if (r != WAIT_OBJECT_0 + (n - 1))
        return FIFO_ERROR;

    // semItems je brojao baš ovu poruku, pa je red sigurno neprazan
    return QueueDequeue(&f->q, out) == DEQUEUE_OK ? FIFO_OK : FIFO_ERROR;
}

int FifoCount(FifoQueue* f)
{
    return QueueCount(&f->q);
}
