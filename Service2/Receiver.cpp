#include "Receiver.h"

#include <stdlib.h>

Receiver* ReceiverCreate(int clientId, SOCKET socket, int outCapacity)
{
    Receiver* r = (Receiver*)calloc(1, sizeof(Receiver));
    if (r == NULL)
        return NULL;

    if (!FifoInit(&r->outQ, outCapacity))
    {
        free(r);
        return NULL;
    }
    r->clientId = clientId;
    r->socket = socket;
    return r;
}

void ReceiverDestroy(Receiver* r)
{
    if (r == NULL)
        return;
    NetClose(r->socket);
    if (r->hSendThread != NULL)
        CloseHandle(r->hSendThread);
    FifoDestroy(&r->outQ);
    free(r);
}
