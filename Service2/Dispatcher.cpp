#include "Dispatcher.h"

#include <stdio.h>
#include <stdlib.h>

/** Upozorava na nepoznatog primaoca, najviše jednom u WARN_INTERVAL_MS: ispis je spor i ne sme da koči TI. */
static void WarnUnknown(Dispatcher* d, int clientId)
{
    ULONGLONG now = GetTickCount64();
    if (d->lastWarnMs != 0 && now - d->lastWarnMs < WARN_INTERVAL_MS)
        return;
    d->lastWarnMs = now;
    printf("Upozorenje: primalac %d nije povezan, poruka odbacena (ukupno: %ld)\n", clientId, d->dropUnknown);
}

DispatchResult DispatchToReceiver(Dispatcher* d, const Message* m)
{
    // lookup i upis su pod istim zaključavanjem mape: primalac ne može da bude uklonjen i uništen između njih
    HashMapLock(d->receivers);

    void* value = NULL;
    Receiver* r = HashMapLookup(d->receivers, m->clientId, &value) ? (Receiver*)value : NULL;

    DispatchResult result = DISPATCH_QUEUED;
    if (r == NULL)
        result = DISPATCH_DROP_UNKNOWN;
    else
    {
        FifoResult pushed = FifoPush(&r->outQ, m, NULL, 0);   // timeout 0: spor primalac ne sme da zaustavi TI
        if (pushed == FIFO_TIMEOUT)
        {
            InterlockedIncrement(&r->dropped);
            result = DISPATCH_DROP_SLOW;
        }
        else if (pushed != FIFO_OK)
            result = DISPATCH_ERROR;
    }

    HashMapUnlock(d->receivers);

    if (result == DISPATCH_DROP_UNKNOWN)
    {
        InterlockedIncrement(&d->dropUnknown);
        WarnUnknown(d, m->clientId);
    }
    else if (result == DISPATCH_DROP_SLOW)
        InterlockedIncrement(&d->dropSlow);
    else if (result == DISPATCH_ERROR)
        InterlockedIncrement(&d->dropError);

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
