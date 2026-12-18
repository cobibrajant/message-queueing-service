#include "Service2Tests.h"
#include "TestFramework.h"
#include "TestSockets.h"
#include "Delivery.h"
#include "Dispatcher.h"
#include "Intake.h"
#include "MessageIo.h"
#include "Protocol.h"

#include <crtdbg.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- pomoćne funkcije

static const DWORD WAIT_MS = 10000;     // gornja granica čekanja; ispravan test završava mnogo ranije

/** Čeka da brojač dostigne vrednost. */
static bool WaitCount(volatile LONG* counter, LONG expected)
{
    ULONGLONG deadline = GetTickCount64() + WAIT_MS;
    while (*counter < expected && GetTickCount64() < deadline)
        Sleep(1);
    return *counter == expected;
}

/** Čeka da u mapi primalaca ostane tačno `expected` klijenata. */
static bool WaitReceivers(Delivery* d, int expected)
{
    ULONGLONG deadline = GetTickCount64() + WAIT_MS;
    while (HashMapCount(&d->receivers) != expected && GetTickCount64() < deadline)
        Sleep(1);
    return HashMapCount(&d->receivers) == expected;
}

/** Šalje poruku kao Servis 1; redni broj ide u waitUs. */
static bool SendSeq(SOCKET s, int clientId, int seq, int size)
{
    static char data[MAX_MSG_SIZE];
    Message m;
    memset(&m, 0, sizeof(m));
    m.clientId = clientId;
    m.priority = seq % NUM_PRIO;
    m.size = size;
    m.data = data;
    m.waitUs = (uint64_t)seq;
    return MessageSend(s, &m);
}

/** Prima jednu poruku kao klijent i proverava primaoca i redni broj. */
static bool RecvSeq(SOCKET s, int clientId, int seq)
{
    Message m;
    if (MessageRecv(s, &m) != RECV_OK)
        return false;
    free(m.data);
    return m.clientId == clientId && m.waitUs == (uint64_t)seq && m.priority == seq % NUM_PRIO;
}

/** Ceo Servis 2 bez prihvata klijenata: TR, TI i TK. */
struct Pipeline
{
    HANDLE hStop;
    FifoQueue inQ;
    Delivery delivery;
    Dispatcher dispatcher;
    HANDLE hDispatch;
    Intake intake;
};

static bool PipelineStart(Pipeline* s)
{
    memset(s, 0, sizeof(*s));
    s->hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (s->hStop == NULL || !FifoInit(&s->inQ, 64) || !DeliveryInit(&s->delivery, s->hStop))
        return false;
    s->dispatcher.inQ = &s->inQ;
    s->dispatcher.receivers = &s->delivery.receivers;
    s->dispatcher.hStopEvent = s->hStop;
    s->hDispatch = CreateThread(NULL, 0, DispatchThread, &s->dispatcher, 0, NULL);
    return s->hDispatch != NULL && IntakeStart(&s->intake, 0, &s->inQ, s->hStop);
}

/** Gasi redom TR, TI pa TK: svaka nit staje pre onih čije podatke koristi. */
static void PipelineStop(Pipeline* s)
{
    IntakeStop(&s->intake);
    CHECK(WaitForSingleObject(s->hDispatch, WAIT_MS) == WAIT_OBJECT_0);
    CloseHandle(s->hDispatch);
    DeliveryStop(&s->delivery);
    FifoDestroy(&s->inQ);
    CloseHandle(s->hStop);
}

static SOCKET ConnectService1(Pipeline* s)
{
    return NetConnect(LOOPBACK, NetLocalPort(s->intake.listener));
}

/** Povezuje primaoca; vraća klijentsku stranu veze ili INVALID_SOCKET. */
static SOCKET ConnectReceiver(Delivery* d, int clientId, int outCapacity)
{
    SocketPair p;
    if (OpenPair(&p) && DeliveryAdd(d, clientId, p.server, outCapacity) == ADD_OK)
    {
        NetClose(p.listener);
        return p.client;
    }
    ClosePair(&p);
    return INVALID_SOCKET;
}

// ---------------------------------------------------------------- TR

static void TestIntakeReconnect()
{
    // veza puca usred poruke: delimična se odbacuje, a Servis 1 može ponovo da se poveže
    Pipeline s;
    REQUIRE(PipelineStart(&s));
    SOCKET c = ConnectReceiver(&s.delivery, 1, 16);
    SOCKET s1 = ConnectService1(&s);
    REQUIRE(c != INVALID_SOCKET && s1 != INVALID_SOCKET);
    CHECK(SendSeq(s1, 1, 0, 100));
    char partial[HDR_SIZE + 10] = { 0 };
    HeaderPack(partial, 1, 0, 100, 1);
    CHECK(SendAll(s1, partial, sizeof(partial)));
    NetClose(s1);

    s1 = ConnectService1(&s);
    REQUIRE(s1 != INVALID_SOCKET);
    CHECK(SendSeq(s1, 1, 1, 100));      // cela poruka ponovo, od prvog bajta zaglavlja
    CHECK(RecvSeq(c, 1, 0));
    CHECK(RecvSeq(c, 1, 1));
    CHECK(WaitCount(&s.intake.received, 2));
    CHECK(s.intake.invalid == 0);
    NetClose(s1);
    NetClose(c);
    PipelineStop(&s);
}

static void TestIntakeInvalidHeader()
{
    Pipeline s;
    REQUIRE(PipelineStart(&s));
    SOCKET s1 = ConnectService1(&s);
    REQUIRE(s1 != INVALID_SOCKET);
    char header[HDR_SIZE];
    HeaderPack(header, 1, 0, MAX_MSG_SIZE + 1, 0);
    CHECK(SendAll(s1, header, HDR_SIZE));
    char c;
    CHECK(!RecvAll(s1, &c, 1));         // Servis 2 zatvara vezu
    CHECK(s.intake.invalid == 1 && s.intake.received == 0);
    NetClose(s1);

    s1 = ConnectService1(&s);           // prihvat i dalje radi
    REQUIRE(s1 != INVALID_SOCKET);
    CHECK(SendSeq(s1, 99, 0, 10));
    CHECK(WaitCount(&s.intake.received, 1));
    NetClose(s1);
    PipelineStop(&s);
}

static void TestIntakeStopWhileFifoFull()
{
    // niko ne prazni FIFO: TR čeka mesto, a gašenje mora da je probudi
    FifoQueue inQ;
    REQUIRE(FifoInit(&inQ, 2));
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    Intake in;
    REQUIRE(hStop != NULL && IntakeStart(&in, 0, &inQ, hStop));
    SOCKET s1 = NetConnect(LOOPBACK, NetLocalPort(in.listener));
    REQUIRE(s1 != INVALID_SOCKET);
    for (int i = 0; i < 5; i++)
        CHECK(SendSeq(s1, 1, i, 10));
    CHECK(WaitCount(&in.received, 2));
    IntakeStop(&in);
    CHECK(in.received == 2 && FifoCount(&inQ) == 2);
    NetClose(s1);
    CloseHandle(hStop);
    FifoDestroy(&inQ);
}

// ---------------------------------------------------------------- TK

static void TestDuplicateReceiverRejected()
{
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    Delivery d;
    REQUIRE(hStop != NULL && DeliveryInit(&d, hStop));
    SOCKET first = ConnectReceiver(&d, 1, 4);
    REQUIRE(first != INVALID_SOCKET);

    SocketPair p;
    REQUIRE(OpenPair(&p));
    CHECK(DeliveryAdd(&d, 1, p.server, 4) == ADD_BUSY);
    CHECK(DeliveryAdd(&d, 2, p.server, 0) == ADD_ERROR);
    char c = 'x';
    CHECK(SendAll(p.server, &c, 1));    // odbijeni socket je ostao otvoren i pripada pozivaocu
    CHECK(HashMapCount(&d.receivers) == 1);
    ClosePair(&p);
    NetClose(first);
    DeliveryStop(&d);
    CloseHandle(hStop);
}

static void TestIdleDisconnectFreesClientId()
{
    // klijent ode dok nema poruka: TK to sama otkrije, pa isti clientId može ponovo da se poveže
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    Delivery d;
    REQUIRE(hStop != NULL && DeliveryInit(&d, hStop));
    SOCKET c = ConnectReceiver(&d, 1, 4);
    REQUIRE(c != INVALID_SOCKET);
    NetClose(c);
    CHECK(WaitReceivers(&d, 0));
    c = ConnectReceiver(&d, 1, 4);
    CHECK(c != INVALID_SOCKET);
    NetClose(c);
    DeliveryStop(&d);
    CloseHandle(hStop);
}

static void TestStopWhileSendBlocked()
{
    // klijent ne čita: TCP baferi se napune, TK stoji u send, a DeliveryStop mora da je odblokira
    HANDLE hStop = CreateEvent(NULL, TRUE, FALSE, NULL);
    Delivery d;
    REQUIRE(hStop != NULL && DeliveryInit(&d, hStop));
    SOCKET c = ConnectReceiver(&d, 1, 4);
    void* value = NULL;
    REQUIRE(c != INVALID_SOCKET && HashMapLookup(&d.receivers, 1, &value));
    Receiver* r = (Receiver*)value;

    bool blocked = false;
    for (int i = 0; i < 20000 && !blocked; i++)     // najviše 80 MB
    {
        Message m;
        memset(&m, 0, sizeof(m));
        m.clientId = 1;
        m.size = MAX_MSG_SIZE;
        m.data = (char*)calloc(1, MAX_MSG_SIZE);
        REQUIRE(m.data != NULL);
        if (FifoPush(&r->outQ, &m, NULL, 300) != FIFO_OK)
        {
            free(m.data);
            blocked = true;
        }
    }
    CHECK(blocked);
    ULONGLONG t0 = GetTickCount64();
    DeliveryStop(&d);
    CHECK(GetTickCount64() - t0 < 5000);
    NetClose(c);
    CloseHandle(hStop);
}

// ---------------------------------------------------------------- ceo lanac

static void TestStuckReceiverDoesNotBlockOthers()
{
    // klijent 1 uopšte ne čita; klijent 2 mora da dobije sve svoje poruke, redom; klijent 9 ne postoji
    const int N = 1000;
    Pipeline s;
    REQUIRE(PipelineStart(&s));
    SOCKET stuck = ConnectReceiver(&s.delivery, 1, 4);
    SOCKET good = ConnectReceiver(&s.delivery, 2, N);
    SOCKET s1 = ConnectService1(&s);
    REQUIRE(stuck != INVALID_SOCKET && good != INVALID_SOCKET && s1 != INVALID_SOCKET);

    bool sent = true;
    for (int i = 0; i < N && sent; i++)
        sent = SendSeq(s1, 1, i, MAX_MSG_SIZE) && SendSeq(s1, 2, i, MAX_MSG_SIZE) && (i % 100 != 0 || SendSeq(s1, 9, i, 10));
    CHECK(sent);

    bool ok = true;
    for (int i = 0; i < N && ok; i++)
        ok = RecvSeq(good, 2, i);
    CHECK(ok);
    CHECK(WaitCount(&s.dispatcher.dropUnknown, N / 100));
    CHECK(s.dispatcher.dropSlow > 0);       // odbačene su samo poruke zaglavljenog klijenta
    CHECK(s.dispatcher.dropError == 0);
    PipelineStop(&s);
    NetClose(stuck);
    NetClose(good);
    NetClose(s1);
}

struct SenderArgs
{
    SOCKET s;
    int count;
    bool ok;
};

static DWORD WINAPI SenderThread(LPVOID p)
{
    SenderArgs* a = (SenderArgs*)p;
    a->ok = true;
    for (int i = 0; i < a->count && a->ok; i++)
        a->ok = SendSeq(a->s, 1, i, 500);
    return 0;
}

static void TestTenThousandMessages()
{
    const int N = 10000;
    Pipeline s;
    REQUIRE(PipelineStart(&s));
    SOCKET c = ConnectReceiver(&s.delivery, 1, N);
    SOCKET s1 = ConnectService1(&s);
    REQUIRE(c != INVALID_SOCKET && s1 != INVALID_SOCKET);
    SenderArgs a = { s1, N, false };
    HANDLE t = CreateThread(NULL, 0, SenderThread, &a, 0, NULL);
    REQUIRE(t != NULL);

    int received = 0;
    while (received < N && RecvSeq(c, 1, received))
        received++;
    CHECK(received == N);       // nijedna nije izgubljena, redosled je očuvan
    CHECK(WaitForSingleObject(t, WAIT_MS) == WAIT_OBJECT_0);
    CHECK(a.ok);
    CloseHandle(t);
    CHECK(WaitCount(&s.delivery.delivered, N));
    NetClose(s1);
    NetClose(c);
    PipelineStop(&s);
}

static DWORD HandleCount()
{
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
}

static void TestStartStopDoesNotLeak()
{
    const int WARMUP = 3;
    const int CYCLES = 20;
    DWORD before = 0;
#ifdef _DEBUG
    _CrtMemState memBefore, memAfter, memDiff;
#endif
    for (int i = 0; i < WARMUP + CYCLES; i++)
    {
        if (i == WARMUP)        // prvi ciklusi: WinSock i CRT prave svoje trajne handle-ove
        {
            before = HandleCount();
#ifdef _DEBUG
            _CrtMemCheckpoint(&memBefore);
#endif
        }
        Pipeline s;
        REQUIRE(PipelineStart(&s));
        SOCKET c = ConnectReceiver(&s.delivery, 1, 4);
        SOCKET s1 = ConnectService1(&s);
        REQUIRE(c != INVALID_SOCKET && s1 != INVALID_SOCKET);
        CHECK(SendSeq(s1, 1, i, 10) && RecvSeq(c, 1, i));
        PipelineStop(&s);       // gašenje dok su obe veze otvorene
        NetClose(s1);
        NetClose(c);
    }
    CHECK(HandleCount() < before + CYCLES);     // curenje bar jednog handle-a po ciklusu bi ovo oborilo
#ifdef _DEBUG
    _CrtMemCheckpoint(&memAfter);
    CHECK(!_CrtMemDifference(&memDiff, &memBefore, &memAfter));
#endif
}

// ---------------------------------------------------------------- pokretanje

void RunService2Tests()
{
    printf("Servis 2 (TR, TI, TK):\n");
    if (!NetInit())
    {
        CHECK(!"NetInit");
        g_testsFailed++;
        return;
    }
    RUN_TEST(TestIntakeReconnect);
    RUN_TEST(TestIntakeInvalidHeader);
    RUN_TEST(TestIntakeStopWhileFifoFull);
    RUN_TEST(TestDuplicateReceiverRejected);
    RUN_TEST(TestIdleDisconnectFreesClientId);
    RUN_TEST(TestStopWhileSendBlocked);
    RUN_TEST(TestStuckReceiverDoesNotBlockOthers);
    RUN_TEST(TestTenThousandMessages);
    RUN_TEST(TestStartStopDoesNotLeak);
    NetCleanup();
}
