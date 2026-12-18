#include "Ingress.h"

#include "Protocol.h"
#include "Timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const int CLIENT_MAP_BUCKETS = 64;
const DWORD ACCEPT_RETRY_MS = 100;     // pauza posle prolazne greške accept-a

/** Prima handshake i registruje klijenta; false ako veza pukne ili je clientId zauzet. */
static bool Register(ClientInfo* c, SOCKET s)
{
    Ingress* in = c->owner;

    char hello[HELLO_SIZE];
    if (!RecvAll(s, hello, HELLO_SIZE))
        return false;
    c->clientId = HelloUnpack(hello);

    // provera i upis pod istim zaključavanjem, da se zauzet clientId razlikuje od neuspelog upisa
    HashMapLock(&in->clients);
    bool taken = HashMapLookup(&in->clients, c->clientId, NULL);
    bool inserted = !taken && HashMapInsert(&in->clients, c->clientId, c);
    HashMapUnlock(&in->clients);

    if (!taken && !inserted)
    {
        printf("Nema memorije za klijenta %d, veza se zatvara\n", c->clientId);
        return false;
    }

    char status = inserted ? HELLO_OK : HELLO_BUSY;
    if (taken)
    {
        InterlockedIncrement(&in->busy);
        printf("Klijent %d je vec povezan, nova veza se odbija\n", c->clientId);
    }

    if (!SendAll(s, &status, sizeof(status)) && inserted)
    {
        HashMapRemove(&in->clients, c->clientId, NULL);
        return false;
    }
    return inserted;
}

/** Prima poruke jednog klijenta i puni redove dok veza traje, zaglavlje je ispravno i nema zaustavljanja. */
static void ReceiveMessages(ClientInfo* c, SOCKET s)
{
    Ingress* in = c->owner;
    char header[HDR_SIZE];

    while (RecvAll(s, header, HDR_SIZE))
    {
        int clientId = 0, priority = 0, size = 0;
        uint64_t waitUs = 0;
        HeaderUnpack(header, &clientId, &priority, &size, &waitUs);

        // provera pre malloc-a: neispravno zaglavlje znači da tok bajtova više nije pouzdan, pa se veza zatvara
        if (!HeaderFieldsValid(priority, size) || clientId != c->clientId)
        {
            InterlockedIncrement(&in->invalid);
            printf("Neispravno zaglavlje od klijenta %d (clientId=%d, priority=%d, size=%d), veza se zatvara\n",
                   c->clientId, clientId, priority, size);
            return;
        }

        Message m;
        memset(&m, 0, sizeof(m));
        m.clientId = clientId;
        m.priority = priority;
        m.size = size;
        m.data = (char*)malloc((size_t)size);
        if (m.data == NULL)
            return;

        Queue* q = &in->queues[priority];
        // pun red zaustavlja samo ovu nit (backpressure); stop event je budi
        if (!RecvAll(s, m.data, size) || QueueReserveSlot(q, in->hStopEvent, INFINITE) != SLOT_ACQUIRED)
        {
            free(m.data);
            return;
        }

        m.tEnqueue = QpcNow();      // posle rezervacije: čekanje na mesto ne ulazi u waitUs
        QueueEnqueue(q, &m);
        InterlockedIncrement(&in->received);
        SetEvent(in->hMsgEvent);
    }
}

/** Uklanja vezu iz liste, zatvara socket i oslobađa strukturu; poslednja veza signalizira hIdleEvent. */
static void Release(ClientInfo* c)
{
    Ingress* in = c->owner;

    EnterCriticalSection(&in->cs);
    if (c->prev != NULL)
        c->prev->next = c->next;
    else
        in->connections = c->next;
    if (c->next != NULL)
        c->next->prev = c->prev;

    NetClose(c->socket);
    CloseHandle(c->hThread);    // nit zatvara svoj handle, pa završene veze ne ostavljaju curenje
    free(c);

    if (--in->connectionCount == 0)
        SetEvent(in->hIdleEvent);
    LeaveCriticalSection(&in->cs);
}

/** Nit jednog klijenta: handshake, prijem poruka, čišćenje. */
static DWORD WINAPI ClientThread(LPVOID param)
{
    ClientInfo* c = (ClientInfo*)param;

    // lokalna kopija: IngressStop sme da zatvori socket i upiše INVALID_SOCKET dok nit čeka u recv
    EnterCriticalSection(&c->owner->cs);
    SOCKET s = c->socket;
    LeaveCriticalSection(&c->owner->cs);

    if (Register(c, s))
    {
        ReceiveMessages(c, s);
        // uklanja se pre zatvaranja soketa: kad klijent vidi kraj veze, njegov clientId je već slobodan
        HashMapRemove(&c->owner->clients, c->clientId, NULL);
    }
    Release(c);
    return 0;
}

/** Pravi ClientInfo i nit za prihvaćeni socket; pri grešci zatvara socket. */
static void StartClient(Ingress* in, SOCKET s)
{
    ClientInfo* c = (ClientInfo*)calloc(1, sizeof(ClientInfo));
    if (c == NULL)
    {
        NetClose(s);
        return;
    }
    c->socket = s;
    c->owner = in;

    // nit kreće tek kad je hThread upisan i veza u listi
    EnterCriticalSection(&in->cs);
    c->hThread = CreateThread(NULL, 0, ClientThread, c, CREATE_SUSPENDED, NULL);
    if (c->hThread == NULL)
    {
        LeaveCriticalSection(&in->cs);
        NetClose(s);
        free(c);
        return;
    }
    c->next = in->connections;
    if (in->connections != NULL)
        in->connections->prev = c;
    in->connections = c;
    in->connectionCount++;
    ResetEvent(in->hIdleEvent);
    ResumeThread(c->hThread);
    LeaveCriticalSection(&in->cs);
}

bool IngressAcceptErrorIsFatal(int error)
{
    return error == WSAENOTSOCK || error == WSAEINVAL || error == WSAEINTR || error == WSAEOPNOTSUPP ||
           error == WSANOTINITIALISED;
}

/** Nit TS1: prihvata klijente dok IngressStop ne zatvori prihvatni socket. */
static DWORD WINAPI AcceptThread(LPVOID param)
{
    Ingress* in = (Ingress*)param;
    ULONGLONG lastWarnMs = 0;
    for (;;)
    {
        SOCKET s = accept(in->listener, NULL, NULL);
        if (s != INVALID_SOCKET)
        {
            StartClient(in, s);
            continue;
        }
        int error = WSAGetLastError();      // pre WaitForSingleObject, koji sme da promeni poslednju grešku
        if (WaitForSingleObject(in->hStopEvent, 0) == WAIT_OBJECT_0)
            return 0;
        if (IngressAcceptErrorIsFatal(error))
        {
            printf("Prihvatni socket vise ne radi (greska %d), novi klijenti se ne primaju\n", error);
            return 0;
        }
        if (error == WSAECONNRESET)         // klijent je odustao pre accept-a
            continue;

        // npr. trenutno nema slobodnih soketa ili bafera: sačekaj pa pokušaj ponovo
        ULONGLONG now = GetTickCount64();
        if (lastWarnMs == 0 || now - lastWarnMs >= WARN_INTERVAL_MS)
        {
            lastWarnMs = now;
            printf("accept nije uspeo (greska %d), pokusaj se ponavlja\n", error);
        }
        if (WaitForSingleObject(in->hStopEvent, ACCEPT_RETRY_MS) == WAIT_OBJECT_0)
            return 0;
    }
}

bool IngressStart(Ingress* in, unsigned short port, Queue* queues, HANDLE hStopEvent, HANDLE hMsgEvent)
{
    memset(in, 0, sizeof(*in));
    in->queues = queues;
    in->hStopEvent = hStopEvent;
    in->hMsgEvent = hMsgEvent;
    in->listener = INVALID_SOCKET;

    if (!HashMapInit(&in->clients, CLIENT_MAP_BUCKETS))
        return false;
    InitializeCriticalSection(&in->cs);
    in->hIdleEvent = CreateEvent(NULL, TRUE, TRUE, NULL);
    in->listener = NetListen(port);
    if (in->hIdleEvent != NULL && in->listener != INVALID_SOCKET)
        in->hAcceptThread = CreateThread(NULL, 0, AcceptThread, in, 0, NULL);

    if (in->hAcceptThread != NULL)
        return true;

    NetClose(in->listener);
    if (in->hIdleEvent != NULL)
        CloseHandle(in->hIdleEvent);
    DeleteCriticalSection(&in->cs);
    HashMapDestroy(&in->clients);
    memset(in, 0, sizeof(*in));
    return false;
}

void IngressStop(Ingress* in)
{
    if (in->hAcceptThread == NULL)
        return;

    SetEvent(in->hStopEvent);   // budi niti koje čekaju mesto u punom redu

    NetClose(in->listener);     // odblokira accept
    WaitForSingleObject(in->hAcceptThread, INFINITE);
    CloseHandle(in->hAcceptThread);

    // posle prihvatne niti nema novih veza; zatvaranje soketa odblokira recv u svim nitima
    EnterCriticalSection(&in->cs);
    for (ClientInfo* c = in->connections; c != NULL; c = c->next)
    {
        NetClose(c->socket);
        c->socket = INVALID_SOCKET;
    }
    LeaveCriticalSection(&in->cs);

    WaitForSingleObject(in->hIdleEvent, INFINITE);
    EnterCriticalSection(&in->cs);      // sačekaj da poslednja nit izađe iz CS pre brisanja
    LeaveCriticalSection(&in->cs);

    CloseHandle(in->hIdleEvent);
    DeleteCriticalSection(&in->cs);
    HashMapDestroy(&in->clients);
    in->hAcceptThread = NULL;
}

unsigned short IngressPort(const Ingress* in)
{
    sockaddr_in addr;
    int len = sizeof(addr);
    if (getsockname(in->listener, (sockaddr*)&addr, &len) == SOCKET_ERROR)
        return 0;
    return ntohs(addr.sin_port);
}
