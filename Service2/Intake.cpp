#include "Intake.h"

#include "MessageIo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Beleži novu vezu; false ako je gašenje već počelo (IntakeStop je onda neće videti). */
static bool SetPeer(Intake* in, SOCKET s)
{
    EnterCriticalSection(&in->cs);
    bool running = WaitForSingleObject(in->hStopEvent, 0) != WAIT_OBJECT_0;
    if (running)
        in->peer = s;
    LeaveCriticalSection(&in->cs);
    return running;
}

/** Zatvara trenutnu vezu; INVALID_SOCKET sprečava da je zatvore i TR i IntakeStop. */
static void ClosePeer(Intake* in)
{
    EnterCriticalSection(&in->cs);
    NetClose(in->peer);
    in->peer = INVALID_SOCKET;
    LeaveCriticalSection(&in->cs);
}

/** Prima poruke sa jedne veze dok ne pukne, ne stigne neispravno zaglavlje ili ne počne gašenje. */
static void ReceiveMessages(Intake* in, SOCKET s)
{
    for (;;)
    {
        Message m;
        RecvStatus status = MessageRecv(s, &m);
        if (status == RECV_INVALID)
        {
            InterlockedIncrement(&in->invalid);
            printf("Neispravno zaglavlje od Servisa 1 (priority=%d, size=%d), veza se zatvara\n", m.priority, m.size);
        }
        if (status != RECV_OK)
            return;

        // pun FIFO zaustavlja TR, pa TCP usporava Servis 1; poruke se ne gube
        if (FifoPush(in->inQ, &m, in->hStopEvent, INFINITE) != FIFO_OK)
        {
            free(m.data);
            return;
        }
        InterlockedIncrement(&in->received);
    }
}

/** Nit TR: accept -> prijem -> zatvaranje veze -> ponovo accept. */
static DWORD WINAPI IntakeThread(LPVOID param)
{
    Intake* in = (Intake*)param;
    for (;;)
    {
        SOCKET s = NetAccept(in->listener, in->hStopEvent);
        if (s == INVALID_SOCKET)
            break;
        if (!SetPeer(in, s))
        {
            NetClose(s);
            break;
        }
        printf("Servis 1 je povezan\n");
        ReceiveMessages(in, s);
        ClosePeer(in);
        printf("Veza sa Servisom 1 je zatvorena\n");
    }

    if (WaitForSingleObject(in->hStopEvent, 0) == WAIT_OBJECT_0)
        return 0;
    printf("Prihvatni socket za Servis 1 vise ne radi\n");
    return 1;
}

bool IntakeStart(Intake* in, unsigned short port, FifoQueue* inQ, HANDLE hStopEvent)
{
    memset(in, 0, sizeof(*in));
    in->inQ = inQ;
    in->hStopEvent = hStopEvent;
    in->peer = INVALID_SOCKET;
    in->listener = NetListen(port);
    if (in->listener == INVALID_SOCKET)
        return false;

    InitializeCriticalSection(&in->cs);
    in->hThread = CreateThread(NULL, 0, IntakeThread, in, 0, NULL);
    if (in->hThread == NULL)
    {
        DeleteCriticalSection(&in->cs);
        NetClose(in->listener);
        return false;
    }
    return true;
}

void IntakeStop(Intake* in)
{
    if (in->hThread == NULL)
        return;

    SetEvent(in->hStopEvent);   // budi TR ako čeka mesto u punom FIFO-u
    NetClose(in->listener);     // odblokira accept
    ClosePeer(in);              // odblokira recv

    WaitForSingleObject(in->hThread, INFINITE);
    CloseHandle(in->hThread);
    in->hThread = NULL;
    DeleteCriticalSection(&in->cs);
}
