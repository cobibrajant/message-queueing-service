#include "Scheduler.h"

#include "MessageIo.h"
#include "Timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const DWORD CONNECT_TIMEOUT_MS = 5000;
const DWORD RECONNECT_DELAY_MS = 1000;

static bool Stopped(const Scheduler* s)
{
    return WaitForSingleObject(s->hStopEvent, 0) == WAIT_OBJECT_0;
}

/** Zatvara vezu; INVALID_SOCKET sprečava da je zatvore i TD i SchedulerStop. */
static void CloseLink(Scheduler* s)
{
    EnterCriticalSection(&s->cs);
    NetClose(s->socket);
    s->socket = INVALID_SOCKET;
    LeaveCriticalSection(&s->cs);
}

/** Beleži novu vezu; false ako je gašenje već počelo (SchedulerStop je onda neće videti). */
static bool SetLink(Scheduler* s, SOCKET socket)
{
    EnterCriticalSection(&s->cs);
    bool running = !Stopped(s);
    if (running)
        s->socket = socket;
    LeaveCriticalSection(&s->cs);
    return running;
}

/** Vraća se sa ispravnom vezom ka Servisu 2 (povezuje se dok ne uspe); false ako je počelo gašenje. */
static bool EnsureConnected(Scheduler* s)
{
    // Servis 2 ništa ne šalje, pa čitljiv socket znači da je veza zatvorena
    if (s->socket != INVALID_SOCKET && NetPeerClosed(s->socket))
    {
        printf("Servis 2 je zatvorio vezu\n");
        CloseLink(s);
    }

    bool reported = false;
    while (s->socket == INVALID_SOCKET && !Stopped(s))
    {
        SOCKET socket = NetConnect(s->config.host, s->config.port, s->hStopEvent, CONNECT_TIMEOUT_MS);
        if (socket != INVALID_SOCKET)
        {
            if (!SetLink(s, socket))
            {
                NetClose(socket);
                return false;
            }
            InterlockedIncrement(&s->connects);
            printf("Povezan na Servis 2 (%s:%u)\n", s->config.host, s->config.port);
            return true;
        }
        if (!reported)      // jedno upozorenje po prekidu, ne po pokušaju
        {
            printf("Servis 2 (%s:%u) nije dostupan, pokusavam ponovo\n", s->config.host, s->config.port);
            reported = true;
        }
        if (WaitForSingleObject(s->hStopEvent, RECONNECT_DELAY_MS) == WAIT_OBJECT_0)
            return false;
    }
    return !Stopped(s);
}

/** Šalje jednu skinutu poruku; dok ne uspe drži je i posle prekida šalje celu ponovo (at-least-once). */
static bool SendMessageToService2(void* context, Message* m)
{
    Scheduler* s = (Scheduler*)context;
    bool waitMeasured = false;
    bool sent = false;
    while (!sent && EnsureConnected(s))
    {
        if (!waitMeasured)      // samo čekanje u redu; pri ponovnom slanju se ne računa ponovo
        {
            m->waitUs = UsSince(m->tEnqueue);
            waitMeasured = true;
        }
        sent = MessageSend(s->socket, m);
        if (!sent)
            CloseLink(s);
    }

    int size = m->size;
    free(m->data);
    m->data = NULL;
    if (!sent)
    {
        InterlockedIncrement(&s->dropped);
        return false;
    }
    InterlockedIncrement(&s->sent);
    return ThrottleWait(&s->throttle, size, s->hStopEvent);
}

/** Nit TD: čeka poruke, pa vrti DRR krugove dok redovi nisu prazni. */
static DWORD WINAPI SchedulerThread(LPVOID param)
{
    Scheduler* s = (Scheduler*)param;
    EnsureConnected(s);

    const DWORD HANDLE_COUNT = 2;
    HANDLE handles[HANDLE_COUNT] = { s->hStopEvent, s->hMsgEvent };
    while (WaitForMultipleObjects(HANDLE_COUNT, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
    {
        // poruke se skidaju samo dok postoji veza; bez nje redovi se pune i koče klijente
        while (DrrHasWork(&s->drr) && EnsureConnected(s))
            if (!DrrRound(&s->drr, SendMessageToService2, s))
                break;
        ThrottleReset(&s->throttle);
    }
    return 0;
}

bool SchedulerStart(Scheduler* s, const SchedulerConfig* config, Queue* queues, HANDLE hStopEvent, HANDLE hMsgEvent)
{
    memset(s, 0, sizeof(*s));
    s->config = *config;
    s->hStopEvent = hStopEvent;
    s->hMsgEvent = hMsgEvent;
    s->socket = INVALID_SOCKET;
    DrrInit(&s->drr, queues, config->quantum);
    ThrottleInit(&s->throttle, config->rateBps);

    InitializeCriticalSection(&s->cs);
    s->hThread = CreateThread(NULL, 0, SchedulerThread, s, 0, NULL);
    if (s->hThread == NULL)
    {
        DeleteCriticalSection(&s->cs);
        return false;
    }
    return true;
}

void SchedulerStop(Scheduler* s)
{
    if (s->hThread == NULL)
        return;

    SetEvent(s->hStopEvent);
    CloseLink(s);       // odblokira send ka Servisu 2 koji ne čita

    WaitForSingleObject(s->hThread, INFINITE);
    CloseHandle(s->hThread);
    s->hThread = NULL;
    DeleteCriticalSection(&s->cs);
}
