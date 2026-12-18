#include "Delivery.h"

#include "MessageIo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const int RECEIVER_MAP_BUCKETS = 64;
const DWORD PEER_PROBE_MS = 1000;   // koliko često TK bez poruka proverava da li je klijent otišao

/** Šalje poruke iz outQ dok veza radi; izlazi na grešku slanja, odlazak klijenta ili hStopEvent. */
static void SendMessages(Delivery* d, Receiver* r, SOCKET s)
{
    for (;;)
    {
        Message m;
        FifoResult popped = FifoPop(&r->outQ, &m, d->hStopEvent, PEER_PROBE_MS);
        if (popped == FIFO_TIMEOUT)
        {
            // bez ove provere bi clientId ostao zauzet dok ne stigne sledeća poruka za klijenta koji je otišao
            if (NetPeerClosed(s))
                return;
            continue;
        }
        if (popped != FIFO_OK)
            return;

        bool sent = MessageSend(s, &m);
        free(m.data);
        if (!sent)
            return;
        InterlockedIncrement(&d->delivered);
    }
}

/** Nit TK: slanje, pa uklanjanje iz mape (posle toga je TI više ne vidi) i oslobađanje primaoca. */
static DWORD WINAPI SendThread(LPVOID param)
{
    Receiver* r = (Receiver*)param;
    Delivery* d = r->owner;

    // lokalna kopija: DeliveryStop sme da zatvori socket i upiše INVALID_SOCKET dok nit čeka u send
    HashMapLock(&d->receivers);
    SOCKET s = r->socket;
    HashMapUnlock(&d->receivers);

    SendMessages(d, r, s);
    printf("Primalac %d vise nije povezan (odbaceno zbog sporosti: %ld)\n", r->clientId, r->dropped);

    HashMapLock(&d->receivers);
    HashMapRemove(&d->receivers, r->clientId, NULL);
    ReceiverDestroy(r);
    if (--d->active == 0)
        SetEvent(d->hIdleEvent);
    HashMapUnlock(&d->receivers);
    return 0;
}

/** Zatvara socket primaoca, što odblokira send u njegovoj niti TK. */
static void CloseReceiverSocket(int, void* value, void*)
{
    Receiver* r = (Receiver*)value;
    NetClose(r->socket);
    r->socket = INVALID_SOCKET;
}

bool DeliveryInit(Delivery* d, HANDLE hStopEvent)
{
    memset(d, 0, sizeof(*d));
    d->hStopEvent = hStopEvent;
    d->hIdleEvent = CreateEvent(NULL, TRUE, TRUE, NULL);
    if (d->hIdleEvent == NULL)
        return false;
    if (!HashMapInit(&d->receivers, RECEIVER_MAP_BUCKETS))
    {
        CloseHandle(d->hIdleEvent);
        d->hIdleEvent = NULL;
        return false;
    }
    return true;
}

AddResult DeliveryAdd(Delivery* d, int clientId, SOCKET socket, int outCapacity)
{
    AddResult result = ADD_ERROR;

    // nit TK pre oslobađanja primaoca traži isto zaključavanje, pa ne može da ga oslobodi dok ga ovde popunjavamo
    HashMapLock(&d->receivers);
    if (HashMapLookup(&d->receivers, clientId, NULL))
        result = ADD_BUSY;
    else
    {
        Receiver* r = ReceiverCreate(clientId, socket, outCapacity);
        if (r != NULL && HashMapInsert(&d->receivers, clientId, r))
        {
            r->owner = d;
            r->hSendThread = CreateThread(NULL, 0, SendThread, r, 0, NULL);
            if (r->hSendThread != NULL)
            {
                d->active++;
                ResetEvent(d->hIdleEvent);
                result = ADD_OK;
            }
            else
                HashMapRemove(&d->receivers, clientId, NULL);
        }
        if (result != ADD_OK && r != NULL)
        {
            r->socket = INVALID_SOCKET;     // socket ostaje pozivaocu
            ReceiverDestroy(r);
        }
    }
    HashMapUnlock(&d->receivers);
    return result;
}

void DeliveryStop(Delivery* d)
{
    if (d->hIdleEvent == NULL)
        return;

    SetEvent(d->hStopEvent);    // budi niti TK koje čekaju poruku
    HashMapForEach(&d->receivers, CloseReceiverSocket, NULL);

    WaitForSingleObject(d->hIdleEvent, INFINITE);
    HashMapLock(&d->receivers);     // sačekaj da poslednja nit otključa mapu pre njenog brisanja
    HashMapUnlock(&d->receivers);

    HashMapDestroy(&d->receivers);
    CloseHandle(d->hIdleEvent);
    d->hIdleEvent = NULL;
}
