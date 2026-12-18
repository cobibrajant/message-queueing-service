#include "Dispatcher.h"

#include <stdio.h>
#include <stdlib.h>

DispatchResult DispatchToReceiver(Dispatcher* d, const Message* m)
{
    // lookup i upis su pod istim zaključavanjem mape: primalac ne može da bude uklonjen i uništen između njih
    HashMapLock(d->receivers);

    void* value = NULL;
    Receiver* r = HashMapLookup(d->receivers, m->clientId, &value) ? (Receiver*)value : NULL;

    DispatchResult result = DISPATCH_QUEUED;
    if (r == NULL)
        result = DISPATCH_DROP_UNKNOWN;
    else if (FifoPush(&r->outQ, m, NULL, 0) != FIFO_OK)   // timeout 0: spor primalac ne sme da zaustavi TI
    {
        InterlockedIncrement(&r->dropped);
        result = DISPATCH_DROP_SLOW;
    }

    HashMapUnlock(d->receivers);

    if (result == DISPATCH_DROP_UNKNOWN)
    {
        InterlockedIncrement(&d->dropUnknown);
        printf("Upozorenje: primalac %d nije povezan, poruka odbacena\n", m->clientId);
    }
    else if (result == DISPATCH_DROP_SLOW)
        InterlockedIncrement(&d->dropSlow);

    if (result != DISPATCH_QUEUED)
        free(m->data);
    return result;
}

DWORD WINAPI DispatchThread(LPVOID param)
{
    Dispatcher* d = (Dispatcher*)param;
    for (;;)
    {
        Message m;
        FifoResult r = FifoPop(d->inQ, &m, d->hStopEvent, INFINITE);
        if (r == FIFO_STOPPED)
            return 0;
        if (r != FIFO_OK)
            return 1;
        DispatchToReceiver(d, &m);
    }
}
